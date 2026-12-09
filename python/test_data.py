import json
import random
import time


# Configuration
SENSOR_COUNT = 5
OUTPUT_FILE = "test_vibration_data.json"


def generate_sensor_data(sensor_id):
    """
    Generate dummy MPU6050 sensor data.
    Sensor 5 simulates vibration.
    """

    if sensor_id == 5:
        # Vibration detected
        ax = random.uniform(-3.0, 3.0)
        ay = random.uniform(-3.0, 3.0)
        az = random.uniform(7.0, 12.0)

        gx = random.uniform(-2.0, 2.0)
        gy = random.uniform(-2.0, 2.0)
        gz = random.uniform(-2.0, 2.0)

    else:
        # Normal condition
        ax = random.uniform(-0.05, 0.05)
        ay = random.uniform(-0.05, 0.05)
        az = random.uniform(9.75, 9.85)

        gx = random.uniform(-0.01, 0.01)
        gy = random.uniform(-0.01, 0.01)
        gz = random.uniform(-0.01, 0.01)

    return {
        "id": sensor_id,
        "ax": round(ax, 3),
        "ay": round(ay, 3),
        "az": round(az, 3),
        "gx": round(gx, 3),
        "gy": round(gy, 3),
        "gz": round(gz, 3)
    }


def generate_data():
    """
    Generate one set of sensor data.
    """

    return {
        "timestamp": int(time.time()),
        "sensors": [
            generate_sensor_data(sensor_id)
            for sensor_id in range(1, SENSOR_COUNT + 1)
        ]
    }


def main():
    # Generate dummy data
    data = generate_data()

    # Save as JSON
    with open(OUTPUT_FILE, "w", encoding="utf-8") as file:
        json.dump(data, file, indent=4)

    print(f"Dummy data generated: {OUTPUT_FILE}")


if __name__ == "__main__":
    main()
