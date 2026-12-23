import argparse
import csv
import json
import math
import os
import tempfile
from pathlib import Path
from zipfile import ZipFile

from openpyxl import Workbook, load_workbook

# =============================================================================
# MQTT Data Processing
# =============================================================================

def process_mqtt_data(payload):
    """
    Parse one batch MQTT packet.
    Expected structure:
      timestamp, module_id, samples[10]
        each sample: sample_id, elapsed_us, sensors[5]
    Returns one flat dictionary per sensor measurement.
    """
    data = json.loads(payload)

    timestamp = int(data["timestamp"])
    module_id = int(data["module_id"])
    samples = data["samples"]

    if not isinstance(samples, list):
        raise ValueError("Invalid samples format")

    processed_data = []

    for sample in samples:
        sample_id = int(sample["sample_id"])
        elapsed_us = int(sample["elapsed_us"])
        sensors = sample["sensors"]

        if not isinstance(sensors, list):
            raise ValueError(f"Invalid sensors format in sample {sample_id}")

        for sensor in sensors:
            sensor_id = int(sensor["id"])

            ax = float(sensor["ax"])
            ay = float(sensor["ay"])
            az = float(sensor["az"])
            gx = float(sensor["gx"])
            gy = float(sensor["gy"])
            gz = float(sensor["gz"])
            offset_us = int(sensor["offset_us"])

            values = [ax, ay, az, gx, gy, gz]
            if not all(math.isfinite(value) for value in values):
                raise ValueError(
                    f"Invalid numerical data: module {module_id}, "
                    f"sample {sample_id}, sensor {sensor_id}"
                )

            if elapsed_us < 0 or offset_us < 0:
                raise ValueError(
                    f"Invalid timing data: sample {sample_id}, sensor {sensor_id}"
                )

            acc_mag = math.sqrt(ax**2 + ay**2 + az**2)
            gyro_mag = math.sqrt(gx**2 + gy**2 + gz**2)

            processed_data.append({
                "timestamp": timestamp,
                "module_id": module_id,
                "sample_id": sample_id,
                "elapsed_us": elapsed_us,
                "sensor_id": sensor_id,
                "offset_us": offset_us,
                "offset_ms": offset_us / 1000.0,
                "ax": ax,
                "ay": ay,
                "az": az,
                "gx": gx,
                "gy": gy,
                "gz": gz,
                "acc_mag": acc_mag,
                "gyro_mag": gyro_mag,
            })

    return processed_data


# =============================================================================
# Excel Export
# =============================================================================

HEADERS = [
    "timestamp",
    "module_id",
    "sample_id",
    "elapsed_us",
    "sensor_id",
    "offset_us",
    "offset_ms",
    "ax",
    "ay",
    "az",
    "gx",
    "gy",
    "gz",
    "acc_mag",
    "gyro_mag",
]


# =============================================================================
# Recovery CSV
# =============================================================================

INTEGER_COLUMNS = {
    "timestamp", "module_id", "sample_id", "elapsed_us",
    "sensor_id", "offset_us"
}


def iter_recovery_csv(csv_path):
    """Read a recovery CSV and restore numeric types for Excel."""
    with Path(csv_path).open("r", encoding="utf-8", newline="") as file:
        reader = csv.DictReader(file)

        if reader.fieldnames != HEADERS:
            raise ValueError("Recovery CSV header does not match HEADERS.")

        for row in reader:
            if None in row or any(row[key] in (None, "") for key in HEADERS):
                raise ValueError(
                    f"Incomplete CSV record at line {reader.line_num}."
                )

            values = {
                key: int(row[key]) if key in INTEGER_COLUMNS else float(row[key])
                for key in HEADERS
            }

            if not all(math.isfinite(value) for value in values.values()):
                raise ValueError(
                    f"Invalid number at CSV line {reader.line_num}."
                )

            yield values


# =============================================================================
# Atomic Excel Export
# =============================================================================

def export_to_excel(
    processed_data,
    file_path="vibration_data_batch.xlsx",
    *,
    append_existing=True,
):
    """
    Write sensor records to a temporary workbook, then replace the output
    only after the temporary workbook has been saved and validated.

    Existing workbooks can be appended to for compatibility. New measurement
    sessions should use append_existing=False and a new output path.
    Returns the number of newly written sensor records.
    """
    file_path = Path(file_path)
    file_path.parent.mkdir(parents=True, exist_ok=True)

    workbook = None
    worksheet = None
    temporary_path = None
    count = 0

    try:
        if file_path.exists():
            if not append_existing:
                raise FileExistsError(f"Output already exists: {file_path}")

            workbook = load_workbook(file_path)

            if "Measurements" not in workbook.sheetnames:
                raise ValueError("Existing workbook has no Measurements sheet.")

            worksheet = workbook["Measurements"]

            existing_headers = [
                worksheet.cell(row=1, column=i + 1).value
                for i in range(len(HEADERS))
            ]

            if existing_headers != HEADERS:
                raise ValueError(
                    "Excel header does not match the batch format."
                )
        else:
            # Stream rows instead of holding the entire measurement in RAM.
            workbook = Workbook(write_only=True)
            worksheet = workbook.create_sheet("Measurements")
            worksheet.append(HEADERS)

        for row in processed_data:
            worksheet.append([row[column] for column in HEADERS])
            count += 1

            # Excel worksheets support 1,048,576 rows, including the header.
            if count > 1_048_575:
                raise ValueError(
                    "Excel row limit exceeded. Keep the recovery CSV."
                )

            if not workbook.write_only and worksheet.max_row > 1_048_576:
                raise ValueError("Excel row limit exceeded.")

        if count == 0:
            return 0

        # A temporary file in the same directory allows atomic replacement.
        # Close its handle before openpyxl opens it (important on Windows).
        with tempfile.NamedTemporaryFile(
            dir=file_path.parent,
            prefix=f".{file_path.stem}_",
            suffix=".xlsx",
            delete=False,
        ) as temporary_file:
            temporary_path = Path(temporary_file.name)

        workbook.save(temporary_path)
        workbook.close()

        # Ensure the ZIP container is readable before publishing it.
        with ZipFile(temporary_path, "r") as archive:
            invalid_member = archive.testzip()
            if invalid_member is not None:
                raise OSError(f"Invalid XLSX member: {invalid_member}")

        with temporary_path.open("r+b") as file:
            file.flush()
            os.fsync(file.fileno())

        if not append_existing and file_path.exists():
            raise FileExistsError(f"Output already exists: {file_path}")

        os.replace(temporary_path, file_path)
        temporary_path = None
        return count

    finally:
        # Close the streaming worksheet even if CSV parsing or saving failed,
        # so the openpyxl temporary XML file is not left open.
        if workbook is not None:
            try:
                if workbook.write_only and worksheet is not None:
                    if not worksheet.closed:
                        worksheet.close()
            finally:
                workbook.close()

        if temporary_path is not None:
            try:
                temporary_path.unlink(missing_ok=True)
            except OSError as error:
                print(f"WARNING: Temporary Excel file could not be removed: {error}")


def export_csv_to_excel(csv_path, file_path):
    """Rebuild a new Excel file from the recovery CSV without overwriting."""
    return export_to_excel(
        iter_recovery_csv(csv_path),
        file_path,
        append_existing=False,
    )


# =============================================================================
# Manual Recovery
# =============================================================================

if __name__ == "__main__":
    parser = argparse.ArgumentParser(
        description="Rebuild an Excel workbook from a recovery CSV."
    )
    parser.add_argument("csv_path", help="Path to the recovery CSV file")
    parser.add_argument("xlsx_path", help="Path to a new Excel workbook")
    args = parser.parse_args()

    try:
        count = export_csv_to_excel(args.csv_path, args.xlsx_path)
        if count:
            print(f"Recovery completed: {args.xlsx_path} ({count} records)")
        else:
            print("Recovery CSV contains no measurement rows.")
    except Exception as error:
        print(f"Recovery failed: {error}")
        print("The original recovery CSV has not been modified.")
        raise SystemExit(1)
