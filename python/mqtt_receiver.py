import csv
import json
import os
import signal
import time
from datetime import datetime
from pathlib import Path

import paho.mqtt.client as mqtt

from data_processor import HEADERS, process_mqtt_data, export_csv_to_excel


# =============================================================================
# MQTT / File Configuration
# =============================================================================

MQTT_BROKER = "localhost"
MQTT_PORT = 1883
MQTT_TOPIC = "vibration/data"

EXCEL_FILE = "2.2_vibration_data.xlsx"

# Flush Python's file buffer after every MQTT packet.
# Sync to disk at this interval while data is being received.
FSYNC_INTERVAL_SECONDS = 1.0
STATUS_INTERVAL_SECONDS = 1.0


# =============================================================================
# Recovery CSV
# =============================================================================

def select_output_paths(file_path):
    """Use a new file name if a previous experiment or recovery CSV exists."""
    excel_path = Path(file_path).resolve()
    excel_path.parent.mkdir(parents=True, exist_ok=True)
    original_path = excel_path

    while True:
        recovery_path = excel_path.with_suffix(".recovery.csv")

        if not excel_path.exists() and not recovery_path.exists():
            return excel_path, recovery_path

        stamp = datetime.now().strftime("%Y%m%d_%H%M%S_%f")
        excel_path = original_path.with_name(
            f"{original_path.stem}_{stamp}{original_path.suffix}"
        )


class RecoveryCSV:
    """Record received sensor rows before creating the final Excel file."""

    def __init__(self, path):
        self.path = Path(path)
        self.file = self.path.open("x", encoding="utf-8", newline="")
        self.writer = csv.DictWriter(self.file, fieldnames=HEADERS)
        self.rows_written = 0
        self.last_sync = time.monotonic()

        try:
            self.writer.writeheader()
            self.file.flush()
            os.fsync(self.file.fileno())
        except BaseException:
            self.file.close()
            raise

    def write_batch(self, rows):
        self.writer.writerows(rows)
        self.file.flush()

        now = time.monotonic()

        if now - self.last_sync >= FSYNC_INTERVAL_SECONDS:
            os.fsync(self.file.fileno())
            self.last_sync = now

        self.rows_written += len(rows)

    def close(self):
        try:
            self.file.flush()
            os.fsync(self.file.fileno())
        finally:
            self.file.close()


# =============================================================================
# MQTT Receiver
# =============================================================================

class Receiver:
    def __init__(self, journal):
        self.journal = journal
        self.stop_requested = False
        self.storage_error = None
        self.connection_error = None
        self.received_packets = 0
        self.invalid_packets = 0
        self.last_status = time.monotonic()

    def request_stop(self, signum=None, frame=None):
        # Do not raise KeyboardInterrupt during a file write or Excel export.
        # The main thread performs the complete shutdown sequence.
        self.stop_requested = True

    def on_connect(self, client, userdata, flags, reason_code, properties):
        if reason_code == 0:
            print("Connected to MQTT broker")

            result, _ = client.subscribe(MQTT_TOPIC)

            if result == mqtt.MQTT_ERR_SUCCESS:
                print(f"Subscribed to topic: {MQTT_TOPIC}")
            else:
                self.connection_error = RuntimeError(
                    f"Subscribe request failed: {result}"
                )
                self.stop_requested = True
        else:
            print(f"Failed to connect. Reason code: {reason_code}")

    def on_message(self, client, userdata, msg):
        if self.storage_error is not None:
            return

        try:
            payload = msg.payload.decode("utf-8")
            rows = process_mqtt_data(payload)
        except (UnicodeDecodeError, json.JSONDecodeError, KeyError,
                TypeError, ValueError, OverflowError) as error:
            self.invalid_packets += 1
            print(f"Data processing error: {error}")
            return

        if not rows:
            return

        try:
            # The MQTT network thread is the only writer.
            # No full Excel rewrite and no bounded queue that drops batches.
            self.journal.write_batch(rows)
        except Exception as error:
            self.storage_error = error
            self.stop_requested = True
            print(f"ERROR: Recovery CSV write failed: {error}")
            return

        self.received_packets += 1

        now = time.monotonic()

        if now - self.last_status >= STATUS_INTERVAL_SECONDS:
            print(
                f"Packets received: {self.received_packets} | "
                f"Sensor records: {self.journal.rows_written} | "
                f"Invalid packets: {self.invalid_packets}"
            )
            self.last_status = now


# =============================================================================
# Main
# =============================================================================

def main():
    excel_path, recovery_path = select_output_paths(EXCEL_FILE)

    try:
        journal = RecoveryCSV(recovery_path)
    except OSError as error:
        print(f"ERROR: Cannot create recovery CSV: {error}")
        return 1

    receiver = Receiver(journal)

    client = mqtt.Client(
        callback_api_version=mqtt.CallbackAPIVersion.VERSION2,
        client_id="Python_Vibration_Receiver",
    )
    client.on_connect = receiver.on_connect
    client.on_message = receiver.on_message

    # A second Ctrl+C must not interrupt the final Excel save.
    # Ctrl+Break on Windows is also treated as a graceful stop.
    handlers = {signal.SIGINT: signal.getsignal(signal.SIGINT)}

    if hasattr(signal, "SIGBREAK"):
        handlers[signal.SIGBREAK] = signal.getsignal(signal.SIGBREAK)

    for sig in handlers:
        signal.signal(sig, receiver.request_stop)

    network_started = False
    connection_attempted = False
    receiver_error = None
    shutdown_error = None
    network_stop_failed = False

    try:
        try:
            print(f"Recovery CSV: {recovery_path}")
            print(f"Excel output: {excel_path}")
            print("Connecting to MQTT broker...")
            connection_attempted = True

            result = client.connect(MQTT_BROKER, MQTT_PORT, 60)

            if result != mqtt.MQTT_ERR_SUCCESS:
                raise RuntimeError(f"MQTT connect failed: {result}")

            if not receiver.stop_requested:
                result = client.loop_start()

                if result != mqtt.MQTT_ERR_SUCCESS:
                    raise RuntimeError(f"MQTT loop_start failed: {result}")

                network_started = True
                print("Waiting for sensor data... Press Ctrl+C to stop.")

            while not receiver.stop_requested:
                time.sleep(0.1)

        except Exception as error:
            receiver_error = error
            print(f"ERROR: Receiver failed: {error}")

        finally:
            print("\nStopping receiver...")

            # Disconnect before stopping the network thread. loop_stop()
            # waits until any active on_message callback has returned.
            if connection_attempted:
                try:
                    client.disconnect()
                except Exception as error:
                    shutdown_error = error
                    print(f"WARNING: MQTT disconnect failed: {error}")

            if network_started:
                try:
                    client.loop_stop()
                except Exception as error:
                    shutdown_error = error
                    network_stop_failed = True
                    print(f"ERROR: MQTT network thread could not stop: {error}")

            # Only close the recovery CSV after the MQTT writer has stopped.
            # In the unlikely event loop_stop itself raises, do not race it.
            if network_stop_failed:
                print("Automatic Excel export skipped. Keep the recovery CSV.")
                return 1

            try:
                journal.close()
            except Exception as error:
                receiver.storage_error = error
                print(f"ERROR: Final CSV sync failed: {error}")

        print(
            f"Packets received: {receiver.received_packets} | "
            f"Sensor records: {journal.rows_written} | "
            f"Invalid packets: {receiver.invalid_packets}"
        )

        if receiver.storage_error is not None:
            print("Automatic Excel export skipped because CSV saving failed.")
            print(f"Keep the recovery CSV: {recovery_path}")
            return 1

        if journal.rows_written == 0:
            print("No sensor records received. No Excel file created.")
            return 1 if receiver_error or receiver.connection_error else 0

        print("Saving Excel... Please wait. Do not close this window.")

        try:
            count = export_csv_to_excel(recovery_path, excel_path)

            if count != journal.rows_written:
                raise RuntimeError(
                    f"Record count mismatch: {count} vs {journal.rows_written}"
                )
        except Exception as error:
            print(f"ERROR: Excel export failed: {error}")
            print(f"All successfully recorded rows remain in: {recovery_path}")
            print("Recover with:")
            print(f'python data_processor.py "{recovery_path}" "recovered.xlsx"')
            return 1

        print(f"Excel saved safely: {excel_path} ({count} sensor records)")
        print(f"Recovery CSV retained: {recovery_path}")

        if receiver_error or receiver.connection_error or shutdown_error:
            print("Receiver stopped with a warning; saved data was retained.")
            return 1

        print("Receiver stopped.")
        return 0

    finally:
        for sig, handler in handlers.items():
            signal.signal(sig, handler)


if __name__ == "__main__":
    raise SystemExit(main())
