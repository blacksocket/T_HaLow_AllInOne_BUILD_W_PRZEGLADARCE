/*
 * T-HaLow All-in-One ESP32-S3 — prototyp integracyjny
 * TX-AH HaLow status/UART + RJ45 bridge (zachowany firmware TX-AH)
 * + ST7789 240x240 + OV5640 DVP + panel WWW 2.4 GHz + lokalne OTA.
 *
 * Brak obsługi microSD: TFT bez CS dzieli GPIO40/41 z kartą.
 * NIE FLASHUJE firmware radiowego TX-AH. Aktualizuje program ESP32-S3.
 * Nieprzetestowane na fizycznej płytce. Najpierw wykonaj backup ESP32-S3.
 */
#include <Arduino.h>
#include <WiFi.h>
#include <Preferences.h>
#include <WebServer.h>
#include <Update.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include "esp_camera.h"
#include "config.h"

SPIClass tftBus(FSPI);
Adafruit_ST7789 tft(&tftBus, -1, PIN_TFT_DC, PIN_TFT_RST);
HardwareSerial &radio = Serial1;
WebServer web(80);
Preferences wifiPrefs;
String pendingWifiSsid;
String pendingWifiPassword;
String wifiNote = "Nie skonfigurowano sieci domowej";
bool wifiConnectPending = false;
unsigned long wifiStartMillis = 0;
const unsigned long WIFI_CONNECT_TIMEOUT = 25000;

bool cameraReady = false;
bool radioResponding = false;
bool radioConnected = false;
int batteryAdc = -1;
String rssiText = "---";
String latestRadioResponse = "";
unsigned long lastStatusPoll = 0;
unsigned long lastDraw = 0;
bool updateStarted = false;

static const char PAGE[] PROGMEM = R"HTML(
<!doctype html><html lang="pl"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>T-HaLow Panel</title><style>
:root{color-scheme:dark;font-family:system-ui,-apple-system,Segoe UI,sans-serif}
body{margin:0;background:#0b1524;color:#e5f5ff}main{max-width:900px;margin:auto;padding:22px}
header{display:flex;justify-content:space-between;align-items:center;border-bottom:1px solid #28435c;padding-bottom:15px}
h1{font-size:23px;margin:0}small,.muted{color:#8eabc0}.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(210px,1fr));gap:14px;margin-top:20px}
.card{background:#15283c;border:1px solid #29465e;border-radius:16px;padding:17px}
.value{font-size:27px;font-weight:650;margin-top:10px;color:#67dcff}a{color:#8ae8ff}
img{display:block;max-width:100%;border-radius:11px;background:#060c17;margin:12px auto}
button{border:0;border-radius:10px;background:#23b9df;color:#061722;padding:11px 16px;font-weight:700;cursor:pointer}
input{font-size:14px}.foot{margin-top:20px;color:#91acbd;font-size:13px}
</style></head><body><main>
<header><div><h1>T-HaLow · Control</h1><small>ESP32-S3 • lokalny panel 2.4 GHz</small></div><span>ST7789 / OV5640</span></header>
<section class="grid"><div class="card">HaLow TX-AH<div class="value" id="ah">...</div></div>
<div class="card">RSSI<div class="value" id="rssi">...</div></div>
<div class="card">Kamera<div class="value" id="cam">...</div></div>
<div class="card">Bateria ADC (surowy odczyt)<div class="value" id="bat">...</div></div></section>
<section class="card" style="margin-top:16px"><h2>Domowe Wi-Fi 2,4 GHz (ESP32-S3)</h2>
<p class="muted">Osobne od Wi-Fi HaLow TX-AH. Panel THaLow-Panel zostaje aktywny.</p>
<p>Status: <strong id="home-status">...</strong><br>Adres IP w sieci: <strong id="home-ip">---</strong><br><span id="home-note" class="muted"></span></p>
<form id="home-form" onsubmit="joinHome(event)"><label>Nazwa sieci (SSID): <input name="ssid" maxlength="32" required autocomplete="off"></label><br><br>
<label>Hasło: <input name="password" type="password" maxlength="63" autocomplete="off"></label><br><br>
<button type="submit">Połącz z Wi-Fi 2,4 GHz</button></form>
<p class="muted">Dane sieci zostaną zapisane na urządzeniu dopiero po uzyskaniu połączenia. Nie wpisuj ich do publicznego GitHuba.</p>
<button onclick="forgetHome()" type="button">Zapomnij domową sieć</button>
</section>
<section class="card" style="margin-top:16px"><h2>Zdjecie OV5640</h2><p class="muted">Przycisk pobiera aktualna klatke JPEG. To nie jest strumien przez Ethernet RJ45.</p>
<button onclick="shot()">Odśwież zdjęcie</button><img id="image" alt="Brak obrazu — sprawdź taśmę kamery i jej zgodność z T-HaLow"></section>
<section class="card" style="margin-top:16px"><h2>Tryb HaLow</h2>
<p class="muted">Domyslnie program NIE zmienia ustawien TX-AH. Ten przycisk wysle komende AT dopiero po Twoim wyborze.</p>
