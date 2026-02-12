#pragma once

// ============================================
// Waveshare ESP32-S3-Touch-LCD-2 Pin Definitions
// Display: 2" IPS LCD, 240x320, ST7789T3
// Touch: CST816D (I2C)
// ============================================

// --- LCD SPI Pins ---
#define LCD_SCLK    39
#define LCD_MOSI    38
#define LCD_MISO    40
#define LCD_DC      42
#define LCD_CS      45
#define LCD_RST     0
#define LCD_BL      1

// --- Touch I2C Pins (CST816D) ---
#define TOUCH_SDA   48
#define TOUCH_SCL   47
#define TOUCH_INT   46

// --- IMU (QMI8658) ---
#define IMU_INT     3

// --- SD Card ---
#define SD_CS       41

// --- Battery ADC ---
#define BATTERY_PIN 5

// --- Camera I2C (SCCB) ---
#define CAM_SCL     16
#define CAM_SDA     21
