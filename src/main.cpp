// THALOW_WIFI_FIX_FULL_SOURCE_REV_L — complete file for GitHub upload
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
<select id="mode"><option value="">Bez zmiany</option><option value="STA">STA</option><option value="AP">AP</option></select>
<button onclick="setMode()">Ustaw tryb</button><p class="muted" id="modeinfo"></p></section>
<section class="card" style="margin-top:16px"><h2>Aktualizacja przez WWW (OTA)</h2>
<p>Po wykonaniu kopii fabrycznego firmware ESP32-S3 możesz wgrać <b>skompilowany plik firmware.bin</b> bez USB.</p>
<form action="/update" method="POST" enctype="multipart/form-data"><input type="file" name="firmware" accept=".bin" required> <button type="submit">Aktualizuj ESP32-S3</button></form></section>
<p class="foot">Port Ethernet RJ45 i siec Wi-Fi HaLow sa obsługiwane przez oddzielny firmware TX-AH (bridge). Ten panel dziala przez Wi-Fi 2,4 GHz ESP32-S3 pod http://192.168.4.1. microSD jest wylaczone z powodu TFT bez CS.</p>
<script>
async function status(){try{const r=await fetch('/api/status',{cache:'no-store'}); const x=await r.json();
const put=(id,t)=>document.getElementById(id).textContent=t;
put('ah',!x.radio?'Brak odpowiedzi':x.connected?'POLACZONY':'Rozlaczony');
put('rssi',x.rssi||'---'); put('cam',x.camera?'GOTOWA':'BRAK'); put('bat',x.battery_adc+' ADC');
put('home-status',x.wifi_connected?('POŁĄCZONY: '+x.wifi_ssid):(x.wifi_connecting?'ŁĄCZENIE...':'BRAK POŁĄCZENIA'));
put('home-ip',x.wifi_connected?x.wifi_ip:'---'); put('home-note',x.wifi_note||'');}catch(e){}}
function shot(){document.getElementById('image').src='/capture.jpg?t='+Date.now()}
async function setMode(){const v=document.getElementById('mode').value;if(!v)return;
if(!confirm('Zmienić tryb modułu HaLow na '+v+'? Może to zerwać bieżące połączenie.'))return;
const r=await fetch('/api/halow/mode',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'mode='+encodeURIComponent(v)});
document.getElementById('modeinfo').textContent=await r.text();status();}
async function joinHome(e){e.preventDefault();const f=document.getElementById('home-form');
const form=new URLSearchParams(new FormData(f));
const r=await fetch('/api/wifi/connect',{method:'POST',body:form});
const msg=await r.text();document.getElementById('home-note').textContent=msg;f.elements.password.value='';status();}
async function forgetHome(){if(!confirm('Usunąć zapisane dane domowej sieci Wi-Fi?'))return;
const r=await fetch('/api/wifi/forget',{method:'POST'});
document.getElementById('home-note').textContent=await r.text();status();}
status();setInterval(status,4500);
</script></main></body></html>
)HTML";

bool requireAuth() {
  if (web.authenticate(PANEL_ADMIN_USER, PANEL_ADMIN_PASS)) return true;
  web.requestAuthentication();
  return false;
}

String queryRadio(const String &command, unsigned long timeoutMs = 900) {
  // Odpowiedzi TX-AH moga byc rozne dla roznych wersji firmware.
  while (radio.available()) radio.read();
  radio.print(command);
  radio.print("\r\n");
  String result;
  result.reserve(320);
  const unsigned long start = millis();
  while ((millis() - start) < timeoutMs) {
    while (radio.available()) {
      int v = radio.read();
      if (v >= 0 && result.length() < 1024) result += char(v);
    }
    if (result.indexOf("OK") >= 0 || result.indexOf("ERROR") >= 0 ||
        result.indexOf("+CONNECTED") >= 0 || result.indexOf("+DISCONNECT") >= 0) break;
    delay(2);
  }
  latestRadioResponse = result;
  return result;
}

void pollRadio() {
  String state = queryRadio("AT+CONN_STATE");
  radioResponding = state.length() > 0;
  radioConnected = state.indexOf("+CONNECTED") >= 0;
  if (radioConnected) {
    String response = queryRadio("AT+RSSI=1");
    // Zachowujemy tekst zamiast zgadywac jego format/liczbe dBm.
    int i = response.indexOf("RSSI");
    if (i >= 0) {
      int colon = response.indexOf(':', i);
      if (colon >= 0) {
        String s = response.substring(colon + 1);
        s.trim();
        int nl = s.indexOf('\n');
        if (nl >= 0) s = s.substring(0, nl);
        rssiText = s.substring(0, 22);
      }
    }
  } else {
    rssiText = "---";
  }
  batteryAdc = analogRead(PIN_BATTERY_ADC);
}

void drawPanel() {
  const uint16_t NAVY = 0x0923, CYAN = 0x06FF, GRAY = 0xA514;
  tft.fillScreen(NAVY);
  tft.setTextWrap(false);
  tft.setTextSize(2);
  tft.setTextColor(CYAN);
  tft.setCursor(14, 14); tft.print("T-HaLow");
  tft.drawFastHLine(12, 43, 216, GRAY);
  tft.setTextSize(1);
  tft.setTextColor(ST77XX_WHITE);
  tft.setCursor(14, 65); tft.print("TX-AH: ");
  tft.print(radioResponding ? (radioConnected ? "CONNECTED" : "DISCONNECTED") : "NO REPLY");
  tft.setCursor(14, 87); tft.print("RSSI: "); tft.print(rssiText);
  tft.setCursor(14, 109); tft.print("OV5640: "); tft.print(cameraReady ? "OK" : "NOT READY");
  tft.setCursor(14, 131); tft.print("Battery ADC: "); tft.print(batteryAdc);
  tft.setCursor(14, 153); tft.print("Ethernet: TX-AH bridge");
  tft.setCursor(14, 175); tft.print("Home WiFi: ");
  tft.print(WiFi.status() == WL_CONNECTED ? "CONNECTED" : "OFFLINE");
  tft.setTextColor(CYAN);
  tft.setCursor(14, 193);
  tft.print(WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : String("AP: 192.168.4.1"));
  tft.setTextColor(GRAY);
  tft.setCursor(14, 221); tft.print("SD disabled / no TFT CS");
}

bool initCamera() {
  camera_config_t c = {};
  c.ledc_channel = LEDC_CHANNEL_0;
  c.ledc_timer = LEDC_TIMER_0;
  c.pin_d0 = CAM_PIN_D0;
  c.pin_d1 = CAM_PIN_D1;
  c.pin_d2 = CAM_PIN_D2;
  c.pin_d3 = CAM_PIN_D3;
  c.pin_d4 = CAM_PIN_D4;
  c.pin_d5 = CAM_PIN_D5;
  c.pin_d6 = CAM_PIN_D6;
  c.pin_d7 = CAM_PIN_D7;
  c.pin_xclk = CAM_PIN_XCLK;
  c.pin_pclk = CAM_PIN_PCLK;
  c.pin_vsync = CAM_PIN_VSYNC;
  c.pin_href = CAM_PIN_HREF;
  c.pin_sccb_sda = CAM_PIN_SIOD;
  c.pin_sccb_scl = CAM_PIN_SIOC;
  c.pin_pwdn = CAM_PIN_PWDN;
  c.pin_reset = CAM_PIN_RESET;
  c.xclk_freq_hz = 20000000;
  c.pixel_format = PIXFORMAT_JPEG;
  const bool ram = psramFound();
  c.frame_size = ram ? FRAMESIZE_VGA : FRAMESIZE_QVGA;
  c.jpeg_quality = 12;
  c.fb_count = 1;
  c.fb_location = ram ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM;
  c.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  esp_err_t err = esp_camera_init(&c);
  if (err != ESP_OK) {
    Serial.printf("Camera init error: 0x%X\n", (unsigned)err);
    return false;
  }
  return true;
}

void handleCapture() {
  if (!requireAuth()) return;
  if (!cameraReady) {
    web.send(503, "text/plain; charset=utf-8", "OV5640 nie zostala uruchomiona. Sprawdz modul i tasme FPC.");
    return;
  }
  camera_fb_t *frame = esp_camera_fb_get();
  if (!frame) {
    web.send(503, "text/plain", "Nie mozna pobrac klatki kamery.");
    return;
  }
  web.sendHeader("Cache-Control", "no-store");
  web.setContentLength(frame->len);
  web.send(200, "image/jpeg", "");
  WiFiClient client = web.client();
  client.write(frame->buf, frame->len);
  esp_camera_fb_return(frame);
}

String jsonEscape(const String &src) {
  String out;
  out.reserve(src.length() + 8);
  for (size_t i = 0; i < src.length(); ++i) {
    char c = src[i];
    if (c == '\\' || c == '\"') { out += '\\'; out += c; }
    else if (c == '\n') out += "\\n";
    else if (c == '\r') out += "\\r";
    else if (c == '\t') out += "\\t";
    else if (static_cast<uint8_t>(c) < 0x20) out += '?';
    else out += c;
  }
  return out;
}

void startHomeConnection(const String &ssid, const String &password) {
  pendingWifiSsid = ssid;
  pendingWifiPassword = password;
  wifiConnectPending = true;
  wifiStartMillis = millis();
  wifiNote = "Trwa łączenie z routerem 2,4 GHz";
  WiFi.begin(ssid.c_str(), password.c_str());
}

void checkHomeConnection() {
  if (!wifiConnectPending) return;
  if (WiFi.status() == WL_CONNECTED) {
    wifiPrefs.begin("homewifi", false);
    wifiPrefs.putString("ssid", pendingWifiSsid);
    wifiPrefs.putString("password", pendingWifiPassword);
    wifiPrefs.end();
    wifiNote = "Połączono. Zapisano ustawienia sieci.";
    wifiConnectPending = false;
    pendingWifiPassword = "";
  } else if (millis() - wifiStartMillis > WIFI_CONNECT_TIMEOUT) {
    wifiNote = "Brak połączenia. Sprawdź SSID, hasło i pasmo 2,4 GHz.";
    wifiConnectPending = false;
    pendingWifiPassword = "";
    WiFi.disconnect(false, false);
  }
}

void handleWifiConnect() {
  if (!requireAuth()) return;
  String ssid = web.arg("ssid");
  String password = web.arg("password");
  if (ssid.isEmpty() || ssid.length() > 32 || password.length() > 63 ||
      (!password.isEmpty() && password.length() < 8)) {
    web.send(400, "text/plain; charset=utf-8", "Błędny SSID lub hasło (WPA: 8–63 znaków).");
    return;
  }
  startHomeConnection(ssid, password);
  web.send(202, "text/plain; charset=utf-8", "Łączenie rozpoczęte. Status pojawi się poniżej.");
}

void handleWifiForget() {
  if (!requireAuth()) return;
  wifiPrefs.begin("homewifi", false);
  wifiPrefs.remove("ssid");
  wifiPrefs.remove("password");
  wifiPrefs.end();
  wifiConnectPending = false;
  pendingWifiPassword = "";
  WiFi.disconnect(false, true);
  wifiNote = "Usunięto zapisane ustawienia Wi-Fi.";
  web.send(200, "text/plain; charset=utf-8", wifiNote);
}

void handleStatus() {
  if (!requireAuth()) return;
  String body = "{\"radio\":";
  body += radioResponding ? "true" : "false";
  body += ",\"connected\":";
  body += radioConnected ? "true" : "false";
  body += ",\"camera\":";
  body += cameraReady ? "true" : "false";
  body += ",\"battery_adc\":";
  body += String(batteryAdc);
  body += ",\"rssi\":\"";
  // RSSI pole ze sterownika; odsiewamy specjalne znaki JSON
  for (size_t i = 0; i < rssiText.length(); ++i) {
    char c = rssiText.charAt(i);
    if ((c >= '0' && c <= '9') || c == '-' || c == '+' || c == '.' || c == ' ' || c == 'd' || c == 'B' || c == 'm') body += c;
  }
  body += "\",\"wifi_connected\":";
  body += WiFi.status() == WL_CONNECTED ? "true" : "false";
  body += ",\"wifi_connecting\":";
  body += wifiConnectPending ? "true" : "false";
  body += ",\"wifi_ssid\":\"" + jsonEscape(WiFi.status() == WL_CONNECTED ? WiFi.SSID() : String("")) + "\"";
  body += ",\"wifi_ip\":\"" + jsonEscape(WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : String("")) + "\"";
  body += ",\"wifi_note\":\"" + jsonEscape(wifiNote) + "\"}";
  web.sendHeader("Cache-Control", "no-store");
  web.send(200, "application/json", body);
}

void handleMode() {
  if (!requireAuth()) return;
  String mode = web.arg("mode");
  if (mode != "STA" && mode != "AP") {
    web.send(400, "text/plain", "Wybierz STA albo AP.");
    return;
  }
  String response = queryRadio(String("AT+MODE=") + mode, 1200);
  web.send(200, "text/plain; charset=utf-8", String("TX-AH: ") + response);
}

void setupWeb() {
  web.on("/", HTTP_GET, []() {
    if (!requireAuth()) return;
    web.send_P(200, "text/html; charset=utf-8", PAGE);
  });
  web.on("/api/status", HTTP_GET, handleStatus);
  web.on("/capture.jpg", HTTP_GET, handleCapture);
  web.on("/api/halow/mode", HTTP_POST, handleMode);
  web.on("/api/wifi/connect", HTTP_POST, handleWifiConnect);
  web.on("/api/wifi/forget", HTTP_POST, handleWifiForget);
  web.on("/update", HTTP_POST,
    []() {
      if (!requireAuth()) return;
      bool ok = updateStarted && !Update.hasError();
      web.send(200, "text/html; charset=utf-8", ok ? "Aktualizacja zakonczona. Urzadzenie uruchomi sie ponownie." : "Blad aktualizacji. Sprawdz konsolę USB.");
      if (ok) { delay(500); ESP.restart(); }
    },
    []() {
      if (!web.authenticate(PANEL_ADMIN_USER, PANEL_ADMIN_PASS)) return;
      HTTPUpload &up = web.upload();
      if (up.status == UPLOAD_FILE_START) {
        updateStarted = Update.begin(UPDATE_SIZE_UNKNOWN);
        Serial.printf("OTA start: %s\n", up.filename.c_str());
      } else if (up.status == UPLOAD_FILE_WRITE) {
        if (updateStarted && Update.write(up.buf, up.currentSize) != up.currentSize) {
          Serial.println("OTA write failed");
          updateStarted = false;
        }
      } else if (up.status == UPLOAD_FILE_END) {
        if (updateStarted) updateStarted = Update.end(true);
        Serial.printf("OTA end: %s\n", updateStarted ? "OK" : "ERROR");
      } else if (up.status == UPLOAD_FILE_ABORTED) {
        Update.abort();
        updateStarted = false;
      }
    }
  );
  web.onNotFound([]() {
    if (!requireAuth()) return;
    web.send(404, "text/plain", "404");
  });
  web.begin();
}

void setup() {
  Serial.begin(115200);
  delay(800);
  Serial.println("\nT-HaLow All-in-One — START");
  Serial.println("UWAGA: Ten kod nie aktualizuje TX-AH. Dzialanie RJ45 zalezy od TX-AH firmware.");
  Serial.println("UWAGA: karta microSD wylaczona (TFT bez CS wspoldzieli GPIO40/41).");
  Serial.println("UWAGA: zmien hasla w include/config.h przed uzyciem.");

  // TFT bez CS: nie inicjalizujemy SD wcale
  tftBus.begin(PIN_TFT_SCLK, -1, PIN_TFT_MOSI, -1);
  tft.init(240, 240, TFT_SPI_MODE);
  tft.setRotation(TFT_ROTATION);
  tft.setSPISpeed(10000000);
  tft.fillScreen(ST77XX_BLACK);
  tft.setTextColor(ST77XX_CYAN);
  tft.setTextSize(2);
  tft.setCursor(14, 40);
  tft.print("T-HaLow START");

  analogReadResolution(12);
  pinMode(PIN_BATTERY_ADC, INPUT);
  radio.begin(AH_BAUD, SERIAL_8N1, PIN_AH_RX, PIN_AH_TX);
  delay(150);
  // NIE ustawiamy trybu/pasma/SSID TX-AH przy starcie.

  cameraReady = initCamera();
  WiFi.mode(WIFI_AP_STA);
  WiFi.setAutoReconnect(true);
  bool apOk = WiFi.softAP(PANEL_AP_SSID, PANEL_AP_PASSWORD);
  Serial.printf("Panel WiFi: %s (AP %s)\n", apOk ? "OK" : "ERROR", PANEL_AP_SSID);
  if (apOk) {
    Serial.print("Otworz http://"); Serial.println(WiFi.softAPIP());
    setupWeb();
    wifiPrefs.begin("homewifi", true);
    String savedSsid = wifiPrefs.getString("ssid", "");
    String savedPassword = wifiPrefs.getString("password", "");
    wifiPrefs.end();
    if (!savedSsid.isEmpty()) startHomeConnection(savedSsid, savedPassword);
  }
  pollRadio();
  drawPanel();
}

void loop() {
  web.handleClient();
  checkHomeConnection();
  if (millis() - lastStatusPoll >= 6000) {
    lastStatusPoll = millis();
    pollRadio();
  }
  if (millis() - lastDraw >= 3000) {
    lastDraw = millis();
    drawPanel();
  }
  delay(3);
}
