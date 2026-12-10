import json
import paho.mqtt.client as mqtt

from data_processor import process_mqtt_data, export_to_excel


# =============================================================================
# MQTT Configuration
# =============================================================================

MQTT_BROKER = "localhost"
MQTT_PORT = 1883
MQTT_TOPIC = "vibration/data"

# Excel output file
EXCEL_FILE = "vibration_data.xlsx"


# =============================================================================
# MQTT Callback: Connection
# =============================================================================

def on_connect(client, userdata, flags, reason_code, properties):

    if reason_code == 0:
        print("Connected to MQTT broker")

        # Subscribe to the vibration data topic
        client.subscribe(MQTT_TOPIC)

        print(f"Subscribed to topic: {MQTT_TOPIC}")

    else:
        print(
            f"Failed to connect to MQTT broker. "
            f"Reason code: {reason_code}"
        )


# =============================================================================
# MQTT Callback: Message Received
# =============================================================================

def on_message(client, userdata, msg):

    try:
        # Decode MQTT payload
        payload = msg.payload.decode("utf-8")

        # Process sensor data
        processed_data = process_mqtt_data(payload)

        # Get timestamp
        timestamp = processed_data[0]["timestamp"]

        print("\n===================================")
        print(f"Timestamp: {timestamp}")

        # Display processed sensor data
        for sensor in processed_data:

            print(f"\nModule ID: {sensor['module_id']}")
            
            print(f"Sensor ID: {sensor['sensor_id']}")

            print(
                f"Offset: {sensor['offset_us']} us "
                f"({sensor['offset_ms']:.3f} ms)"
            )

            print(
                f"Acceleration: "
                f"X={sensor['ax']:.3f}, "
                f"Y={sensor['ay']:.3f}, "
                f"Z={sensor['az']:.3f}"
            )

            print(
                f"Gyroscope: "
                f"X={sensor['gx']:.3f}, "
                f"Y={sensor['gy']:.3f}, "
                f"Z={sensor['gz']:.3f}"
            )

            print(
                f"Acceleration Magnitude: "
                f"{sensor['acc_mag']:.3f} m/s^2"
            )

            print(
                f"Gyroscope Magnitude: "
                f"{sensor['gyro_mag']:.3f} rad/s"
            )

        # Export data to Excel
        export_to_excel(processed_data, EXCEL_FILE)

        print(f"\nExcel updated: {EXCEL_FILE}")

    except (
        UnicodeDecodeError,
        json.JSONDecodeError,
        KeyError,
        TypeError,
        ValueError,
        OSError
    ) as e:

        print(f"Data processing error: {e}")


# =============================================================================
# MQTT Client
# =============================================================================

client = mqtt.Client(
    callback_api_version=mqtt.CallbackAPIVersion.VERSION2,
    client_id="Python_Vibration_Receiver"
)

# Set callback functions
client.on_connect = on_connect
client.on_message = on_message


# =============================================================================
# Main
# =============================================================================

print("Connecting to MQTT broker...")

client.connect(MQTT_BROKER, MQTT_PORT, 60)

print("Waiting for sensor data...")

# Start MQTT loop
client.loop_forever()
