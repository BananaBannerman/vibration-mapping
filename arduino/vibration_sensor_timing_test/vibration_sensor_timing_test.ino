
#include <Wire.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>
#include <RTClib.h>
#include <stdint.h>
#include <limits.h>

// =============================================================================
// Project: Multi-Sensor Vibration Measurement System
// Purpose: Measure AD0 switching and MPU6050 reading time
// =============================================================================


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

#define SENSOR_COUNT 2

const int ad0Pins[SENSOR_COUNT] = {
  // 13, 14, 27, 32, 33
  13, 14
};

Adafruit_MPU6050 mpu[SENSOR_COUNT];

RTC_DS3231 rtc;


// =============================================================================
// Measurement Configuration
// =============================================================================

// Sampling frequency: 100 Hz
#define SAMPLING_FREQ 100

// Sampling interval: 10 ms
#define SAMPLE_INTERVAL_US (1000000UL / SAMPLING_FREQ)

// AD0 switching stabilization time
#define AD0_SETTLE_TIME_US 200

// Report statistics every 100 measurement cycles
#define REPORT_INTERVAL 100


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
};

SensorData sensorData[SENSOR_COUNT];


// =============================================================================
// Timing Data
// =============================================================================

struct TimingData {

  // Time required for AD0 selection
  uint32_t selectTime;

  // Time from the first sensor's cycle start
  // to the current sensor's read start
  uint32_t readStartOffset;

  // Time required to read sensor data
  uint32_t readDuration;
};

TimingData timingData[SENSOR_COUNT];


// =============================================================================
// Timing Statistics
// =============================================================================

// Use 64-bit integers for accumulated time
uint64_t selectSum[SENSOR_COUNT] = {};
uint64_t readSum[SENSOR_COUNT] = {};
uint64_t offsetSum[SENSOR_COUNT] = {};

uint32_t selectMin[SENSOR_COUNT];
uint32_t selectMax[SENSOR_COUNT];

uint32_t readMin[SENSOR_COUNT];
uint32_t readMax[SENSOR_COUNT];

uint32_t offsetMin[SENSOR_COUNT];
uint32_t offsetMax[SENSOR_COUNT];

uint32_t cycleDurationMin = UINT32_MAX;
uint32_t cycleDurationMax = 0;
uint64_t cycleDurationSum = 0;

uint32_t reportCount = 0;


// =============================================================================
// Global Variables
// =============================================================================

uint32_t previousTime = 0;


// =============================================================================
// AD0 Control
// =============================================================================

// Set all AD0 pins to LOW
void allAD0Low() {

  for (int i = 0; i < SENSOR_COUNT; i++) {
    digitalWrite(ad0Pins[i], LOW);
  }
}


// Select one sensor by setting its AD0 pin to HIGH
void selectSensor(int index) {

  allAD0Low();

  digitalWrite(ad0Pins[index], HIGH);

  // Wait for address switching stabilization
  delayMicroseconds(AD0_SETTLE_TIME_US);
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

  // Adjust RTC if power was lost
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

    // Select target sensor
    selectSensor(i);

    // Initialize MPU6050 at address 0x69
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

    // Reset AD0 pins
    allAD0Low();

    Serial.print("MPU6050 #");
    Serial.print(i + 1);
    Serial.println(" initialized.");

    delay(10);
  }

  Serial.println("All MPU6050 sensors initialized.");
}


// =============================================================================
// Initialize Timing Statistics
// =============================================================================

void initializeStatistics() {

  for (int i = 0; i < SENSOR_COUNT; i++) {

    selectSum[i] = 0;
    readSum[i] = 0;
    offsetSum[i] = 0;

    selectMin[i] = UINT32_MAX;
    readMin[i] = UINT32_MAX;
    offsetMin[i] = UINT32_MAX;

    selectMax[i] = 0;
    readMax[i] = 0;
    offsetMax[i] = 0;
  }

  cycleDurationMin = UINT32_MAX;
  cycleDurationMax = 0;
  cycleDurationSum = 0;

  // Important: Reset measurement count
  reportCount = 0;
}


// =============================================================================
// Sensor Data Acquisition and Timing
// =============================================================================

void readSensor(int index, uint32_t cycleStart) {

  // Start AD0 selection timing
  uint32_t selectStart = micros();

  // Select target sensor
  selectSensor(index);

  // Start sensor reading timing
  uint32_t readStart = micros();

  sensors_event_t accel;
  sensors_event_t gyro;
  sensors_event_t temp;

  // Read accelerometer and gyroscope
  mpu[index].getEvent(&accel, &gyro, &temp);

  // End sensor reading timing
  uint32_t readEnd = micros();

  // Store accelerometer data
  sensorData[index].ax = accel.acceleration.x;
  sensorData[index].ay = accel.acceleration.y;
  sensorData[index].az = accel.acceleration.z;

  // Store gyroscope data
  sensorData[index].gx = gyro.gyro.x;
  sensorData[index].gy = gyro.gyro.y;
  sensorData[index].gz = gyro.gyro.z;

  // Store timing information
  timingData[index].selectTime =
    readStart - selectStart;

  timingData[index].readStartOffset =
    readStart - cycleStart;

  timingData[index].readDuration =
    readEnd - readStart;

  // Reset all AD0 pins
  allAD0Low();
}


// =============================================================================
// Collect Timing Statistics
// =============================================================================

void collectStatistics() {

  for (int i = 0; i < SENSOR_COUNT; i++) {

    uint32_t select = timingData[i].selectTime;
    uint32_t read = timingData[i].readDuration;
    uint32_t offset = timingData[i].readStartOffset;

    // Accumulate values
    selectSum[i] += select;
    readSum[i] += read;
    offsetSum[i] += offset;

    // Minimum and maximum
    if (select < selectMin[i]) {
      selectMin[i] = select;
    }

    if (select > selectMax[i]) {
      selectMax[i] = select;
    }

    if (read < readMin[i]) {
      readMin[i] = read;
    }

    if (read > readMax[i]) {
      readMax[i] = read;
    }

    if (offset < offsetMin[i]) {
      offsetMin[i] = offset;
    }

    if (offset > offsetMax[i]) {
      offsetMax[i] = offset;
    }
  }

  reportCount++;
}


// =============================================================================
// Print RTC Date and Time
// =============================================================================

void printDateTime(const DateTime& dt) {

  char buffer[24];

  snprintf(
    buffer,
    sizeof(buffer),
    "%04d-%02d-%02d %02d:%02d:%02d",
    dt.year(),
    dt.month(),
    dt.day(),
    dt.hour(),
    dt.minute(),
    dt.second()
  );

  Serial.print(buffer);
}


// =============================================================================
// Print Timing Results
// =============================================================================

void printResults() {

  // Get RTC time once per report
  DateTime measurementTime = rtc.now();

  Serial.println();
  Serial.println("========== TIMING RESULTS ==========");

  Serial.print("DateTime: ");
  printDateTime(measurementTime);
  Serial.println();

  Serial.println(
    "sensor,"
    "avg_select,min_select,max_select,"
    "avg_read,min_read,max_read,"
    "avg_offset,min_offset,max_offset"
  );

  for (int i = 0; i < SENSOR_COUNT; i++) {

    Serial.print(i + 1);
    Serial.print(",");

    // AD0 selection time
    Serial.print(
      (double)selectSum[i] / reportCount, 2
    );
    Serial.print(",");
    Serial.print(selectMin[i]);
    Serial.print(",");
    Serial.print(selectMax[i]);
    Serial.print(",");

    // Sensor reading time
    Serial.print(
      (double)readSum[i] / reportCount, 2
    );
    Serial.print(",");
    Serial.print(readMin[i]);
    Serial.print(",");
    Serial.print(readMax[i]);
    Serial.print(",");

    // Reading start offset
    Serial.print(
      (double)offsetSum[i] / reportCount, 2
    );
    Serial.print(",");
    Serial.print(offsetMin[i]);
    Serial.print(",");
    Serial.println(offsetMax[i]);
  }

  // Print total sensor acquisition time
  Serial.println();
  Serial.println("Cycle duration:");

  Serial.print("Average: ");
  Serial.print(
    (double)cycleDurationSum / reportCount, 2
  );
  Serial.println(" us");

  Serial.print("Minimum: ");
  Serial.print(cycleDurationMin);
  Serial.println(" us");

  Serial.print("Maximum: ");
  Serial.print(cycleDurationMax);
  Serial.println(" us");

  Serial.println("====================================");

  // Reset statistics for the next report
  initializeStatistics();
}


// =============================================================================
// Setup
// =============================================================================

void setup() {

  Serial.begin(115200);

  // Initialize AD0 pins
  for (int i = 0; i < SENSOR_COUNT; i++) {

    pinMode(ad0Pins[i], OUTPUT);
    digitalWrite(ad0Pins[i], LOW);
  }

  // Initialize MPU6050 I2C bus
  Wire.begin(
    MPU_SDA,
    MPU_SCL,
    MPU_I2C_FREQ
  );

  // Initialize RTC I2C bus
  Wire1.begin(
    RTC_SDA,
    RTC_SCL,
    RTC_I2C_FREQ
  );

  delay(100);

  // Initialize RTC
  initializeRTC();

  // Initialize MPU6050 sensors
  initializeSensors();

  // Initialize statistics
  initializeStatistics();

  // Initialize sampling timer
  previousTime = micros();

  Serial.println();
  Serial.println("Measurement system ready.");
  Serial.println("Sampling frequency: 100 Hz");
  Serial.println("Sensor count: 5");
  Serial.println("Report interval: 100 cycles");
}


// =============================================================================
// Main Loop
// =============================================================================

void loop() {

  uint32_t currentTime = micros();

  // Execute measurement at 100 Hz
  if ((uint32_t)(currentTime - previousTime) >= SAMPLE_INTERVAL_US) {

    previousTime += SAMPLE_INTERVAL_US;

    // Start measurement cycle
    uint32_t cycleStart = micros();

    // Read all sensors sequentially
    for (int i = 0; i < SENSOR_COUNT; i++) {

      readSensor(i, cycleStart);
    }

    // End measurement cycle
    uint32_t cycleEnd = micros();

    uint32_t cycleDuration = cycleEnd - cycleStart;

    // Collect timing statistics
    collectStatistics();

    // Cycle duration statistics
    cycleDurationSum += cycleDuration;

    if (cycleDuration < cycleDurationMin) {
      cycleDurationMin = cycleDuration;
    }

    if (cycleDuration > cycleDurationMax) {
      cycleDurationMax = cycleDuration;
    }

    // Print results every 100 cycles
    if (reportCount >= REPORT_INTERVAL) {

      printResults();
    }
  }
}
