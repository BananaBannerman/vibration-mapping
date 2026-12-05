import json
import paho.mqtt.client as mqtt

# MQTT configuration
MQTT_BROKER = "localhost"
MQTT_PORT = 1883
MQTT_TOPIC = "vibration/data"

# Called when the client connects to the broker
def on_connect(client, userdata, flags, reason_code, properties):
    if reason_code == 0:
        print("Connected to MQTT broker")

        # Subscribe to the vibration data topic
        client.subscribe(MQTT_TOPIC)
        print(f"Subscribed to topic: {MQTT_TOPIC}")

    else:
        print(f"Failed to connect to MQTT broker. Reason code: {reason_code}")

# Called when a message is received from the broker
def on_message(client, userdata, msg):
    try:
        # Decode the JSON payload
        payload = msg.payload.decode("utf-8")
        data = json.loads(payload)

        # Get timestamp
        timestamp = data["timestamp"]

        print("\n-------------------------------")
        print(f"Timestamp: {timestamp}")

        # Get sensor data
        for sensor in data["sensors"]:
            print(f"\nSensor ID: {sensor['id']}")
            print(f"Acceleration: "
                  f"X={sensor['ax']}, "
                  f"Y={sensor['ay']}, "
                  f"Z={sensor['az']}")

            print(f"Gyroscope]: "
                  f"X={sensor['gx']}, "
                  f"Y={sensor['gy']}, "
                  f"Z={sensor['gz']}")

    except (UnicodeDecodeError, json.JSONDecodeError, KeyError, TypeError) as e:
        print(f"Data processing error: {e}")

# Create MQTT client
client = mqtt.Client(
    callback_api_version=mqtt.CallbackAPIVersion.VERSION2,
    client_id="Python_Vibration_Receiver",
)

# Set callback functions
client.on_connect = on_connect
client.on_message = on_message

# Client to MQTT Broker
print("Connect to MQTT broker...")
client.connect(MQTT_BROKER, MQTT_PORT, 60)

# Start MQTT Loop
client.loop_forever()
