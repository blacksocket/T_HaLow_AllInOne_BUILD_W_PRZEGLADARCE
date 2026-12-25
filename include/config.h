#pragma once

// LILYGO T-HaLow V1.0, wedlug oficjalnego examples/TX_AH_Rx00p_STA/utilities.h
// https://github.com/Xinyuan-LilyGO/T-Halow/blob/master/examples/TX_AH_Rx00p_STA/utilities.h
// Uwaga: dla wersji płytek/taśm FPC potwierdz zgodnosc sprzetowa kamery.

// Dostep do lokalnego panelu WWW (Wi-Fi 2.4 GHz ESP32-S3, nie TX-AH)
#define PANEL_AP_SSID       "THaLow-Panel"
#define PANEL_AP_PASSWORD   "ZMIEN_TO_HASLO_2026" // minimum 8 znakow; ZMIEN przed uzyciem
#define PANEL_ADMIN_USER    "admin"
#define PANEL_ADMIN_PASS    "ZMIEN_ADMIN_2026"    // ZMIEN, inne niz haslo Wi-Fi

// ST7789 ZJY-IPS130-V2.0, 7 pinow, bez CS.
// GPIO40/41 sa WSPOLDZIELONE z gniazdem microSD: karta SD nie moze byc uzywana.
#define PIN_TFT_SCLK 41
#define PIN_TFT_MOSI 40
#define PIN_TFT_DC    6
#define PIN_TFT_RST   7
#define TFT_ROTATION  0
#define TFT_SPI_MODE  SPI_MODE3 // jesli brak obrazu sproboj SPI_MODE0

// Modul TX-AH: UART1, konfiguracja fabryczna zachowana!
#define PIN_AH_RX 4
#define PIN_AH_TX 5
#define AH_BAUD  115200

// Kamera DVP, zgodnie z oficjalnym przykladem LILYGO (NIE pinoutem XIAO)
#define CAM_PIN_PWDN  -1
#define CAM_PIN_RESET 18
#define CAM_PIN_XCLK   8
#define CAM_PIN_SIOD   2
#define CAM_PIN_SIOC   1
#define CAM_PIN_D0    14
#define CAM_PIN_D1    47
#define CAM_PIN_D2    48
#define CAM_PIN_D3    21
#define CAM_PIN_D4    13
#define CAM_PIN_D5    11
#define CAM_PIN_D6    10
#define CAM_PIN_D7     9
#define CAM_PIN_VSYNC 16
#define CAM_PIN_HREF  17
#define CAM_PIN_PCLK  12

// Odczyt surowego ADC; bez niepotwierdzonego przeliczenia na poziom baterii
#define PIN_BATTERY_ADC 3
