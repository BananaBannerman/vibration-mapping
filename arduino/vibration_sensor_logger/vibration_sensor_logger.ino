// =============================================================================
// Project: Multi-Sensor Vibration Measurement System
// 
// Description:
// This program reads vibration data from five MPU6050 sensors
// connected to a single ESP32 using a shared I2C bus.
//
// Each sensor's I2C address is switched between 0x68 and 0x69
// by controlling its AD0 pin through individual GPIO pins.
//
// Only one sensor is assigned address 0x69 at a time.
// The ESP32 sequentially selects each sensor and reads
// its accelerometer and gyroscope data.
//
// Measurement Configuration:
// - Microcontroller: ESP32
// - Sensors: 5 x MPU6050
// - I2C Address: 0x69 (selected sensor)
// - I2C Communication: 400 kHz
// - Sampling Frequency: 100 Hz
//
// Pin Configuration:
// - MPU6050 SDA: GPIO 21
// - MPU6050 SCL: GPIO 22
// - AD0 Control: GPIO 13, 14, 27, 32, 33
// - RTC SDA: GPIO 25
// - RTC SCL: GPIO 26
//
// Note:
// Sensor data is temporarily stored in memory.
// RTC synchronization and MQTT transmission will be implemented separately.
// =============================================================================


// to do 
// Rename MQTT Client name


// =============================================================================
// Library
// =============================================================================

#include "secrets.h"
#include <WiFi.h>
#include <PubSubClient.h>
#include <Wire.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>
#include <RTClib.h>

// =============================================================================
// I2C Configuration
// =============================================================================

// I2C Bus 0: MPU6050
#define MPU_SDA 21
#define MPU_SCL 22
#define MPU_I2C_FREQ 400000
#define MPU_ADDR 0x69

// I2C Bus 1: DS3231
#define RTC_SDA 25
#define RTC_SCL 26
#define RTC_I2C_FREQ 100000

// =============================================================================
// Sensor Configuration
// =============================================================================

// Modele ID (1-5)
#define MODULE_ID 2
#define SENSOR_COUNT 5

// AD0 Control GPIO Pins
const int ad0Pins[SENSOR_COUNT] = {
  // 13, 14, 27, 32, 33
  13, 14, 27, 32, 33
};

// MPU6050 Objects
Adafruit_MPU6050 mpu[SENSOR_COUNT];

// =============================================================================
// RTC Configuration
// =============================================================================

// RTC Object
RTC_DS3231 rtc;

// =============================================================================
// Measurement Configuration
// =============================================================================

// Sampling Frequency: 100 Hz
#define SAMPLING_FREQ 100

// Sampling Interval: 10 ms
#define SAMPLE_INTERVAL_US (1000000UL / SAMPLING_FREQ)

// =============================================================================
// MQTT Configuration
// =============================================================================

const char* MQTT_TOPIC = "vibration/data";

WiFiClient wifiClient;
PubSubClient mqttClient(wifiClient);

// MQTT publishing interval
#define MQTT_PUBLISH_INTERVAL_MS 1000
unsigned long previousMqttPublish = 0;

// =============================================================================
// Sensor Data
// =============================================================================

struct SensorData {
  float ax;
  float ay;
  float az;

  float gx;
  float gy;
  float gz;

  // Read start offset from the measurement cycle
  uint32_t offset_us;
};

// Sensor Data Storage
SensorData sensorData[SENSOR_COUNT];

// =============================================================================
// Global Variables
// =============================================================================

// Measurement Timestamp
DateTime measurementTime;

// Sampling Timer
unsigned long previousTime = 0;

// =============================================================================
// AD0 Control
// =============================================================================

// Set all AD0 pins to LOW
void allAD0Low() {
  for (int i = 0; i < SENSOR_COUNT; i++) {
    digitalWrite(ad0Pins[i], LOW);
  }
}

// Selected a sensor by setting its AD0 pin to HIGH
void selectSensor(int index) {
  allAD0Low();

  digitalWrite(ad0Pins[index], HIGH);

  // Wait for I2C address switching
  delayMicroseconds(200);
}

// =============================================================================
// RTC Initialization
// =============================================================================

void initializeRTC() {

  Serial.println("Initializing DS3231...");
  
  if (!rtc.begin(&Wire1)) {
    Serial.println("DS3231 initialization failed!");
    while (1) {
      delay(100);
    }
  }
  
  // Set RTC time if power was lost
  if (rtc.lostPower()) {
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
    Serial.println("RTC time adjusted to compile time.");
  }

  Serial.println("DS3231 initialized.");
}

// =============================================================================
// MPU6050 Initialization
// =============================================================================

void initializeSensors() {

  Serial.println("Initializing MPU6050 sensors...");

  for (int i = 0; i < SENSOR_COUNT; i++) {

    // Select the sensor
    selectSensor(i);

    // Initialize the selected sensor at address 0x69
    if (!mpu[i].begin(MPU_ADDR, &Wire)) {

      Serial.print("MPU6050 #");
      Serial.print(i + 1);
      Serial.println(" initialization failed!");

      while (1) {
        delay(100);
      }
    }

    // Accelerometer range: +/- 8G
    mpu[i].setAccelerometerRange(MPU6050_RANGE_8_G);

    // Gyroscope range: +/- 500 deg/s
    mpu[i].setGyroRange(MPU6050_RANGE_500_DEG);

    // Digital Low Pass Filter: 44 Hz
    mpu[i].setFilterBandwidth(MPU6050_BAND_44_HZ);

    Serial.print("MPU6050 #");
    Serial.print(i + 1);
    Serial.println(" initialized.");

    // Reset all AD0
    allAD0Low();

    delay(10);
  }

  Serial.println("All MPU6050 sensors initialized.");
}

// =============================================================================
// Sensor Data Acquisition
// =============================================================================

void readSensor(int index, uint32_t cycleStartUs) {

  // Select the target sensor (address 0x69)
  selectSensor(index);

  // Record sensor read start offset
  sensorData[index].offset_us = micros() - cycleStartUs;

  sensors_event_t accel;
  sensors_event_t gyro;
  sensors_event_t temp;

  // Read accelerometer and gyroscope data
  mpu[index].getEvent(&accel, &gyro, &temp);

  // Store accelerometer data
  sensorData[index].ax = accel.acceleration.x;
  sensorData[index].ay = accel.acceleration.y;
  sensorData[index].az = accel.acceleration.z;

  // Store gyroscope data
  sensorData[index].gx = gyro.gyro.x;
  sensorData[index].gy = gyro.gyro.y;
  sensorData[index].gz = gyro.gyro.z;

  // Reset all AD0 pins
  allAD0Low();
}

// =====================================================
// Wi-Fi Initialization
// =====================================================
void initializeWiFi() {
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  Serial.print("Connecting to Wi-Fi");

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println();
  Serial.println("Wi-Fi connected");
  Serial.print("ESP32 IP address: ");
  Serial.println(WiFi.localIP());
}

// =====================================================
// MQTT Connection
// =====================================================
void connectMQTT() {
  if (mqttClient.connected()) {
    return;
  }

  Serial.print("Connecting to MQTT Broker...");

  // Generate MQTT Client ID
  char mqttClientId[32];
  snprintf(mqttClientId, sizeof(mqttClientId), "ESP32Client_%d", MODULE_ID);

  if (mqttClient.connect(mqttClientId)) {
    Serial.print("connected: ");
    Serial.println(mqttClientId);
  } else {
    Serial.print("failed, state=");
    Serial.println(mqttClient.state());
  }
}

// =====================================================
// MQTT Data Publishing
// =====================================================
void publishSensorData() {
  if (!mqttClient.connected()) {
    return;
  }

  char payload[1024];

  int length = snprintf(
  payload,
  sizeof(payload),
  "{\"timestamp\":%lu,\"module_id\":%d,\"sensors\":[",
  measurementTime.unixtime(),
  MODULE_ID
  );

  for (int i = 0; i < SENSOR_COUNT; i++) {
    length += snprintf(
      payload + length,
      sizeof(payload) - length,
      "%s{\"id\":%d,\"ax\":%.3f,\"ay\":%.3f,\"az\":%.3f,\"gx\":%.3f,\"gy\":%.3f,\"gz\":%.3f,\"offset_us\":%lu}",
      (i == 0) ? "" : ",",
      i + 1,
      sensorData[i].ax,
      sensorData[i].ay,
      sensorData[i].az,
      sensorData[i].gx,
      sensorData[i].gy,
      sensorData[i].gz,
      (unsigned long)sensorData[i].offset_us
    );

    if (length >= sizeof(payload)) {
      Serial.println("MQTT payload buffer overflow");
      return;
    }
  }

  length += snprintf(
    payload + length,
    sizeof(payload) - length,
    "]}"
  );

  if (length >= sizeof(payload)) {
    Serial.println("MQTT payload buffer overflow");
    return;
  }

  mqttClient.publish(MQTT_TOPIC, payload);
}

// =============================================================================
// Setup
// =============================================================================

void setup() {

  Serial.begin(115200);

  // Initialize AD0 control pins
  for (int i = 0; i < SENSOR_COUNT; i++) {
    pinMode(ad0Pins[i], OUTPUT);
    digitalWrite(ad0Pins[i], LOW);
  }

  // Initialize I2C Bus 0 (MPU6050)
  Wire.begin(MPU_SDA, MPU_SCL, MPU_I2C_FREQ);

  // Initialize I2C Bus 1 (DS3231)
  Wire1.begin(RTC_SDA, RTC_SCL, RTC_I2C_FREQ);

  delay(100);

  // Initialize RTC
  initializeRTC();

  // Initialize MPU6050 sensors
  initializeSensors();

  // Initialize sampling timer
  previousTime = micros();

  // Wi-Fi initialization
  initializeWiFi();

  // MQTT initialization
  mqttClient.setServer(MQTT_SERVER, MQTT_PORT);
  mqttClient.setBufferSize(1024);
  connectMQTT();

  Serial.println("Measurement system ready.");
}

// =============================================================================
// Main Loop
// =============================================================================

void loop() {

  // Maintain MQTT connection
  mqttClient.loop();

  // Reconnect to MQTT Broker if disconnected
  static unsigned long lastReconnectAttempt = 0;

  if (!mqttClient.connected()) {
    if (millis() - lastReconnectAttempt >= 5000) {
      lastReconnectAttempt = millis();
      connectMQTT();
    }
  }

  unsigned long currentTime = micros();

  // Execute measurement at 100 Hz
  if (currentTime - previousTime >= SAMPLE_INTERVAL_US) {

    previousTime = currentTime;

    // Get RTC timestamp for this measurement cycle
    measurementTime = rtc.now();

    // Record the start time of this measurement cycle
    uint32_t cycleStartUs = micros();

    // Read all sensors sequentially
    for (int i = 0; i < SENSOR_COUNT; i++) {
      readSensor(i, cycleStartUs);
    }

    // Publish sensor data every 1000 ms
    if (millis() - previousMqttPublish >= MQTT_PUBLISH_INTERVAL_MS) {
      previousMqttPublish = millis();
      publishSensorData();
    }

    // =========================================================================
    // Serial Monitor Output
    // Note:
    // Serial output may affect the sampling frequency.
    // The actual sampling frequency should be measured
    // with serial output disabled
    // =========================================================================

    Serial.println("===================================");

    Serial.print("Time: ");
    Serial.print(measurementTime.timestamp());
    Serial.print(" | ");
    
    Serial.print("Micros: ");
    Serial.println(currentTime);

    Serial.print("Module ID: ");
    Serial.println(MODULE_ID);

    for (int i = 0; i < SENSOR_COUNT; i++) {

      Serial.print("Sensor ");
      Serial.print(i + 1);

      // Read start offset
      Serial.print(" | Offset ");
      Serial.print(sensorData[i].offset_us);
      Serial.print(" us");

      // Accelerometer
      Serial.print(" | AX ");
      Serial.print(sensorData[i].ax, 3);

      Serial.print(" | AY ");
      Serial.print(sensorData[i].ay, 3);

      Serial.print(" | AZ ");
      Serial.print(sensorData[i].az, 3);

      // Gyroscope
      Serial.print(" | GX ");
      Serial.print(sensorData[i].gx, 3);

      Serial.print(" | GY ");
      Serial.print(sensorData[i].gy, 3);

      Serial.print(" | GZ ");
      Serial.println(sensorData[i].gy, 3);
    }

    // Debug output interval
    // delay(1000);
  }
}


