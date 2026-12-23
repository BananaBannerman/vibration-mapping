// =============================================================================
// Project: Multi-Sensor Vibration Measurement System
// 5 x MPU6050 per ESP32, 100 Hz sampling, 10 samples per MQTT packet
// =============================================================================

#include "secrets.h"
#include <WiFi.h>
#include <PubSubClient.h>
#include <Wire.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>
#include <RTClib.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

// =============================================================================
// I2C Configuration
// =============================================================================

#define MPU_SDA 21
#define MPU_SCL 22
#define MPU_I2C_FREQ 400000
#define MPU_ADDR 0x69

#define RTC_SDA 25
#define RTC_SCL 26
#define RTC_I2C_FREQ 100000

// =============================================================================
// Module / Sensor Configuration
// =============================================================================

// Change this value for each ESP32: 1, 2, 3, 4, or 5.
#define MODULE_ID 1
#define SENSOR_COUNT 5

#if MODULE_ID == 1
  #define SYNC_PIN 23
#else
  #define SYNC_PIN 34
#endif

const int ad0Pins[SENSOR_COUNT] = {13, 14, 27, 32, 33};

// =============================================================================
// Sampling / MQTT Configuration
// =============================================================================

#define SAMPLING_FREQ 100
#define SAMPLE_INTERVAL_US (1000000UL / SAMPLING_FREQ)

// 10 samples = 100 ms of data per MQTT packet.
#define SAMPLES_PER_PACKET 10

// MQTT payload buffer. Increase only if the payload-overflow message appears.
#define MQTT_PAYLOAD_SIZE 8192

const char* MQTT_TOPIC = "vibration/data";

WiFiClient wifiClient;
PubSubClient mqttClient(wifiClient);

// =============================================================================
// Data Structures
// =============================================================================

struct SensorData {
  float ax;
  float ay;
  float az;
  float gx;
  float gy;
  float gz;
  uint32_t offset_us;
};

struct SampleRecord {
  uint32_t sample_id;
  uint32_t elapsed_us;  // Elapsed time from the synchronization edge
  SensorData sensors[SENSOR_COUNT];
};

struct SampleBatch {
  uint32_t timestamp;   // DS3231 Unix timestamp at the start of this packet
  SampleRecord samples[SAMPLES_PER_PACKET];
};

Adafruit_MPU6050 mpu[SENSOR_COUNT];
RTC_DS3231 rtc;

SensorData currentSensorData[SENSOR_COUNT];

QueueHandle_t sampleQueue = nullptr;
SampleBatch currentBatch;
uint8_t batchIndex = 0;
uint32_t nextSampleId = 0;
uint32_t droppedBatches = 0;

// =============================================================================
// Timing / Synchronization
// =============================================================================

volatile bool syncReceived = false;
volatile uint32_t syncStartUs = 0;
bool measurementStarted = false;
uint32_t previousTime = 0;

void IRAM_ATTR onSyncSignal() {
  if (!syncReceived) {
    syncStartUs = micros();
    syncReceived = true;
  }
}

// =============================================================================
// AD0 Control
// =============================================================================

void allAD0Low() {
  for (int i = 0; i < SENSOR_COUNT; i++) {
    digitalWrite(ad0Pins[i], LOW);
  }
}

void selectSensor(int index) {
  allAD0Low();
  digitalWrite(ad0Pins[index], HIGH);
  delayMicroseconds(200);
}

// =============================================================================
// RTC / MPU6050 Initialization
// =============================================================================

void initializeRTC() {
  Serial.println("Initializing DS3231...");

  if (!rtc.begin(&Wire1)) {
    Serial.println("DS3231 initialization failed!");
    while (true) delay(100);
  }

  if (rtc.lostPower()) {
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
    Serial.println("RTC time adjusted to compile time.");
  }

  Serial.println("DS3231 initialized.");
}

void initializeSensors() {
  Serial.println("Initializing MPU6050 sensors...");

  for (int i = 0; i < SENSOR_COUNT; i++) {
    selectSensor(i);

    if (!mpu[i].begin(MPU_ADDR, &Wire)) {
      Serial.print("MPU6050 #");
      Serial.print(i + 1);
      Serial.println(" initialization failed!");
      while (true) delay(100);
    }

    mpu[i].setAccelerometerRange(MPU6050_RANGE_8_G);
    mpu[i].setGyroRange(MPU6050_RANGE_500_DEG);
    mpu[i].setFilterBandwidth(MPU6050_BAND_44_HZ);

    Serial.print("MPU6050 #");
    Serial.print(i + 1);
    Serial.println(" initialized.");

    allAD0Low();
    delay(10);
  }

  Serial.println("All MPU6050 sensors initialized.");
}

// =============================================================================
// Sensor Acquisition
// =============================================================================

void readSensor(int index, uint32_t cycleStartUs) {
  selectSensor(index);

  currentSensorData[index].offset_us = micros() - cycleStartUs;

  sensors_event_t accel;
  sensors_event_t gyro;
  sensors_event_t temp;

  mpu[index].getEvent(&accel, &gyro, &temp);

  currentSensorData[index].ax = accel.acceleration.x;
  currentSensorData[index].ay = accel.acceleration.y;
  currentSensorData[index].az = accel.acceleration.z;

  currentSensorData[index].gx = gyro.gyro.x;
  currentSensorData[index].gy = gyro.gyro.y;
  currentSensorData[index].gz = gyro.gyro.z;

  allAD0Low();
}

// =============================================================================
// Wi-Fi / MQTT
// =============================================================================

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

void connectMQTT() {
  if (mqttClient.connected()) return;

  char mqttClientId[32];
  snprintf(mqttClientId, sizeof(mqttClientId), "ESP32Client_%d", MODULE_ID);

  Serial.print("Connecting to MQTT Broker...");
  if (mqttClient.connect(mqttClientId)) {
    Serial.print("connected: ");
    Serial.println(mqttClientId);
  } else {
    Serial.print("failed, state=");
    Serial.println(mqttClient.state());
  }
}

// Build one JSON packet containing 10 samples x 5 sensors.
bool buildPayload(const SampleBatch& batch, char* payload, size_t payloadSize) {
  size_t length = 0;

  int written = snprintf(
    payload,
    payloadSize,
    "{\"timestamp\":%lu,\"module_id\":%d,\"samples\":[",
    (unsigned long)batch.timestamp,
    MODULE_ID
  );

  if (written < 0 || (size_t)written >= payloadSize) return false;
  length = (size_t)written;

  for (int s = 0; s < SAMPLES_PER_PACKET; s++) {
    const SampleRecord& sample = batch.samples[s];

    written = snprintf(
      payload + length,
      payloadSize - length,
      "%s{\"sample_id\":%lu,\"elapsed_us\":%lu,\"sensors\":[",
      (s == 0) ? "" : ",",
      (unsigned long)sample.sample_id,
      (unsigned long)sample.elapsed_us
    );

    if (written < 0 || (size_t)written >= payloadSize - length) return false;
    length += (size_t)written;

    for (int i = 0; i < SENSOR_COUNT; i++) {
      const SensorData& d = sample.sensors[i];

      written = snprintf(
        payload + length,
        payloadSize - length,
        "%s{\"id\":%d,\"ax\":%.3f,\"ay\":%.3f,\"az\":%.3f,"
        "\"gx\":%.3f,\"gy\":%.3f,\"gz\":%.3f,\"offset_us\":%lu}",
        (i == 0) ? "" : ",",
        i + 1,
        d.ax, d.ay, d.az,
        d.gx, d.gy, d.gz,
        (unsigned long)d.offset_us
      );

      if (written < 0 || (size_t)written >= payloadSize - length) return false;
      length += (size_t)written;
    }

    written = snprintf(payload + length, payloadSize - length, "]}");
    if (written < 0 || (size_t)written >= payloadSize - length) return false;
    length += (size_t)written;
  }

  written = snprintf(payload + length, payloadSize - length, "]}");
  if (written < 0 || (size_t)written >= payloadSize - length) return false;
  length += (size_t)written;

  return length < payloadSize;
}

// MQTT runs in its own task so a network publish does not block the sampling loop.
// This task is the only task that calls PubSubClient methods.
void mqttTask(void* parameter) {
  static char payload[MQTT_PAYLOAD_SIZE];

  for (;;) {
    if (!mqttClient.connected()) {
      connectMQTT();
      vTaskDelay(pdMS_TO_TICKS(2000));
      continue;
    }

    mqttClient.loop();

    SampleBatch batch;
    if (xQueueReceive(sampleQueue, &batch, pdMS_TO_TICKS(5)) == pdTRUE) {
      if (!buildPayload(batch, payload, sizeof(payload))) {
        Serial.println("MQTT payload buffer overflow; batch discarded.");
      } else if (!mqttClient.publish(MQTT_TOPIC, payload)) {
        Serial.println("MQTT publish failed; batch discarded.");
      }
    }

    vTaskDelay(1);
  }
}

// =============================================================================
// Synchronization Signal (Module 1 only)
// =============================================================================

void sendSyncSignal() {
  Serial.println("Sending synchronization signal...");

  // Record close to the rising edge; child modules timestamp the same edge.
  syncStartUs = micros();
  digitalWrite(SYNC_PIN, HIGH);
  syncReceived = true;

  delay(1);
  digitalWrite(SYNC_PIN, LOW);

  Serial.println("Synchronization signal sent.");
}

// =============================================================================
// Setup
// =============================================================================

void setup() {
  Serial.begin(115200);

#if MODULE_ID == 1
  pinMode(SYNC_PIN, OUTPUT);
  digitalWrite(SYNC_PIN, LOW);
#else
  pinMode(SYNC_PIN, INPUT);
  attachInterrupt(digitalPinToInterrupt(SYNC_PIN), onSyncSignal, RISING);
#endif

  // Initialize AD0 GPIOs before selecting any MPU6050.
  for (int i = 0; i < SENSOR_COUNT; i++) {
    pinMode(ad0Pins[i], OUTPUT);
    digitalWrite(ad0Pins[i], LOW);
  }

  Wire.begin(MPU_SDA, MPU_SCL, MPU_I2C_FREQ);
  Wire1.begin(RTC_SDA, RTC_SCL, RTC_I2C_FREQ);
  delay(100);

  initializeRTC();
  initializeSensors();

  initializeWiFi();

  mqttClient.setServer(MQTT_SERVER, MQTT_PORT);
  if (!mqttClient.setBufferSize(MQTT_PAYLOAD_SIZE)) {
    Serial.println("Failed to allocate MQTT buffer!");
    while (true) delay(100);
  }

  // Queue holds up to 3 packets while the MQTT task transmits them.
  sampleQueue = xQueueCreate(3, sizeof(SampleBatch));
  if (sampleQueue == nullptr) {
    Serial.println("Failed to create sample queue!");
    while (true) delay(100);
  }

  // MQTT task runs separately from the sampling loop.
  BaseType_t taskCreated = xTaskCreatePinnedToCore(
    mqttTask,
    "MQTT Task",
    8192,
    nullptr,
    1,
    nullptr,
    0
  );

  if (taskCreated != pdPASS) {
    Serial.println("Failed to create MQTT task!");
    while (true) delay(100);
  }

  Serial.println("Measurement system ready.");
  Serial.println("Module 1: send 's' in Serial Monitor to start synchronization.");
}

// =============================================================================
// Main Loop: 100 Hz Sampling
// =============================================================================

void loop() {
#if MODULE_ID == 1
  if (!syncReceived && Serial.available() > 0) {
    char command = Serial.read();
    if (command == 's' || command == 'S') {
      sendSyncSignal();
    }
  }
#endif

  if (!syncReceived) {
    delay(1);
    return;
  }

  if (!measurementStarted) {
    noInterrupts();
    uint32_t startTime = syncStartUs;
    interrupts();

    previousTime = startTime;
    measurementStarted = true;
    Serial.println("Measurement started!");
  }

  uint32_t currentTime = micros();

  if ((uint32_t)(currentTime - previousTime) >= SAMPLE_INTERVAL_US) {
    previousTime += SAMPLE_INTERVAL_US;

    uint32_t cycleStartUs = micros();

    // Store the RTC timestamp once, at the start of each 10-sample packet.
    if (batchIndex == 0) {
      currentBatch.timestamp = rtc.now().unixtime();
    }

    for (int i = 0; i < SENSOR_COUNT; i++) {
      readSensor(i, cycleStartUs);
    }

    SampleRecord& record = currentBatch.samples[batchIndex];
    record.sample_id = nextSampleId++;
    record.elapsed_us = cycleStartUs - syncStartUs;

    for (int i = 0; i < SENSOR_COUNT; i++) {
      record.sensors[i] = currentSensorData[i];
    }

    batchIndex++;

    if (batchIndex >= SAMPLES_PER_PACKET) {
      // Non-blocking queue write: sampling never waits for network transmission.
      if (xQueueSend(sampleQueue, &currentBatch, 0) != pdTRUE) {
        droppedBatches++;
        Serial.print("WARNING: MQTT queue full. Dropped batches = ");
        Serial.println(droppedBatches);
      }

      batchIndex = 0;
    }

    // Keep serial output low-rate to reduce timing disturbance.
    if ((nextSampleId % 100) == 0) {
      Serial.print("Samples acquired: ");
      Serial.print(nextSampleId);
      Serial.print(" | Dropped batches: ");
      Serial.println(droppedBatches);
    }
  }
}
