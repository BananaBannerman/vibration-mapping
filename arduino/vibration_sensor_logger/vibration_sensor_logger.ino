#include <Wire.h>

#define MPU_ADDR 0x68

#define PWR_MGMT_1   0x6B
#define ACCEL_CONFIG 0x1C
#define ACCEL_XOUT_H 0x3B

void writeRegister(byte reg, byte value) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(reg);
  Wire.write(value);
  Wire.endTransmission();
}

int16_t read16(byte reg) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(reg);
  Wire.endTransmission(false);

  Wire.requestFrom(MPU_ADDR, (byte)2);

  byte high = Wire.read();
  byte low  = Wire.read();

  return (int16_t)((high << 8) | low);
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  Wire.begin(21, 22);

  Serial.println("MPU6050 加速度テスト");

  // スリープ解除
  writeRegister(PWR_MGMT_1, 0x00);

  // 加速度 ±2g
  writeRegister(ACCEL_CONFIG, 0x00);

  delay(100);

  Serial.println("開始");
}

void loop() {
  int16_t ax_raw = read16(ACCEL_XOUT_H);
  int16_t ay_raw = read16(ACCEL_XOUT_H + 2);
  int16_t az_raw = read16(ACCEL_XOUT_H + 4);

  float ax = ax_raw / 16384.0;
  float ay = ay_raw / 16384.0;
  float az = az_raw / 16384.0;

  Serial.print("X: ");
  Serial.print(ax, 3);
  Serial.print(" g, ");

  Serial.print("Y: ");
  Serial.print(ay, 3);
  Serial.print(" g, ");

  Serial.print("Z: ");
  Serial.print(az, 3);
  Serial.println(" g");

  delay(100);
}