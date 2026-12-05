import json
import math

def process_mqtt_data(payload):
    # Parse JSON
    data = json.loads(payload)

    # Get timestamp
    timestamp = data["timestamp"]

    # Get sensor data
    sensors = data["sensors"]

    if not isinstance(sensor, list):
        raise ValueError("Invalid sensor data format")

    processed_data = []

    for sensor in sensors:
        # Extract sensor value
        sensor_id = int(sensor["id"])

        ax = float(sensor["ax"])
        ay = float(sensor["ay"])
        az = float(sensor["az"])

        gx = float(sensor["gx"])
        gy = float(sensor["gy"])
        gz = float(sensor["gz"])

        values = [ax, ay, az, gx, gy, gz]

        if not all(math.isfinite(value) for value in values):
            raise ValueError(f"Invalid numerical data: Sensor {sensor_id}")

        # Calculated acceleration magnitude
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
            "sensor_id": sensor_id,
            "ax":ax,
            "ay":ay,
            "az":az,
            "gx":gx,
            "gy":gy,
            "gz":gz,
            "acceleration_magnitude": acceleration_magnitude,
            "gyroscope_magnitude": gyroscope_magnitude
        })

    return processed_data