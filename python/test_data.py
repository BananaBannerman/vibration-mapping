import json
from data_processor import process_mqtt_data


# Sample MQTT payload
test_payload = {
    "timestamp": 1796252156,
    "sensors": [
        {
            "id": 1,
            "ax": 0.017,
            "ay": -0.041,
            "az": 9.009,
            "gx": -0.013,
            "gy": -0.002,
            "gz": -0.007
        },
        {
            "id": 2,
            "ax": -1.226,
            "ay": -0.299,
            "az": 9.402,
            "gx": -0.023,
            "gy": 0.005,
            "gz": -0.018
        }
    ]
}


# Convert dictionary to JSON string
payload = json.dumps(test_payload)

# Process data
results = process_mqtt_data(payload)

# Display results
for result in results:
    print("------------------------------")
    print(f"Sensor ID: {result['sensor_id']}")
    print(f"Acceleration Magnitude: "
          f"{result['acceleration_magnitude']:.3f} m/s^2")
    print(f"Gyroscope Magnitude: "
          f"{result['gyroscope_magnitude']:.3f} deg/s")
