import json
import math
from pathlib import Path
from openpyxl import Workbook, load_workbook


# =============================================================================
# Data Processing
# =============================================================================

def process_mqtt_data(payload):
    """
    Parse MQTT JSON data and calculate vibration-related values.
    """

    # Parse JSON
    data = json.loads(payload)

    # Get timestamp
    timestamp = data["timestamp"]

    # Get module ID
    module_id = int(data["module_id"])

    # Get sensor data
    sensors = data["sensors"]

    if not isinstance(sensors, list):
        raise ValueError("Invalid sensor data format")

    processed_data = []

    for sensor in sensors:

        # Extract sensor ID
        sensor_id = int(sensor["id"])

        # Extract acceleration data
        ax = float(sensor["ax"])
        ay = float(sensor["ay"])
        az = float(sensor["az"])

        # Extract gyroscope data
        gx = float(sensor["gx"])
        gy = float(sensor["gy"])
        gz = float(sensor["gz"])

        # Extract read start offset
        offset_us = int(sensor["offset_us"])

        values = [ax, ay, az, gx, gy, gz]

        if not all(math.isfinite(value) for value in values):
            raise ValueError(
                f"Invalid numerical data: Sensor {sensor_id}"
            )

        if offset_us < 0:
            raise ValueError(
                f"Invalid offset: Sensor {sensor_id}"
            )

        # Calculate acceleration magnitude
        acceleration_magnitude = math.sqrt(
            ax**2 + ay**2 + az**2
        )

        # Calculate gyroscope magnitude
        gyroscope_magnitude = math.sqrt(
            gx**2 + gy**2 + gz**2
        )

        # Store processed data
        processed_data.append({
            "timestamp": timestamp,
            "module_id": module_id,
            "sensor_id": sensor_id,

            "offset_us": offset_us,
            "offset_ms": offset_us / 1000.0,

            "ax": ax,
            "ay": ay,
            "az": az,

            "gx": gx,
            "gy": gy,
            "gz": gz,

            "acc_mag": acceleration_magnitude,
            "gyro_mag": gyroscope_magnitude
        })

    return processed_data


# =============================================================================
# Excel Export
# =============================================================================

def export_to_excel(
    processed_data,
    file_path="vibration_data.xlsx"
):
    """
    Append processed sensor data to an Excel worksheet.
    """

    if not processed_data:
        return

    file_path = Path(file_path)

    headers = [
        "timestamp",
        "module_id",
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
        "gyro_mag"
    ]

    # Load existing workbook or create a new one
    if file_path.exists():
        workbook = load_workbook(file_path)
        worksheet = workbook["Measurements"]
    else:
        workbook = Workbook()
        worksheet = workbook.active
        worksheet.title = "Measurements"

        # Write header
        worksheet.append(headers)

    # Append sensor data
    for row in processed_data:
        worksheet.append([
            row["timestamp"],
            row["module_id"],
            row["sensor_id"],
            row["offset_us"],
            row["offset_ms"],
            row["ax"],
            row["ay"],
            row["az"],
            row["gx"],
            row["gy"],
            row["gz"],
            row["acc_mag"],
            row["gyro_mag"]
        ])

    # Save workbook
    workbook.save(file_path)
