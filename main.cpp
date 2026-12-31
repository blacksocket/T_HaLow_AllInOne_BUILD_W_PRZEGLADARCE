// T-HaLow REV. O — TX-AH SSID, scan, channel, peer diagnostics — 2026-12-31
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
String halowModeRaw = "Oczekiwanie na odczyt";
String halowMode = "---";
String halowPairEvent = "---";   // Asynchroniczny tekst z TX-AH, nie gwarancja połaczenia
String lastPairAction = "Brak akcji"; // Pamięć działania ESP32, nie stan TX-AH
unsigned long lastModePoll = 0;
unsigned long scanStartedAt = 0;
bool scanPending = false;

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
input,select{font-size:14px;padding:8px;margin:4px 0;border-radius:8px;background:#0b1524;color:#e5f5ff;border:1px solid #446075}
button{margin:4px}pre{white-space:pre-wrap;overflow-wrap:anywhere;line-height:1.55;background:#081324;border:1px solid #28435c;padding:12px;border-radius:10px;font-size:12px}
.good{color:#8bf9a9}.warn{color:#ffc479}.foot{margin-top:20px;color:#91acbd;font-size:13px}
</style></head><body><main>
<header><div><h1>T-HaLow · Control REV. O</h1><small>ESP32-S3 • lokalny panel 2.4 GHz • ID: <b id="board-id">...</b></small></div><span>ST7789 / OV5640</span></header>
<section class="grid"><div class="card">HaLow TX-AH<div class="value" id="ah">...</div></div>
<div class="card">RSSI<div class="value" id="rssi">...</div><progress id="rssi-bar" max="100" value="0" style="width:100%"></progress></div>
<div class="card">SSID TX-AH<div class="value" id="actual-ssid">---</div></div>
<div class="card">Częstotliwości skonfigurowane<div class="value" id="actual-freq">---</div><small>Szerokość: <b id="actual-bw">---</b></small></div>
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
<section class="card" style="margin-top:16px"><h2>Tryb HaLow TX-AH</h2>
<p class="muted">Odczyt pochodzi bezposrednio z modulu radiowego przez UART (AT+MODE?).</p>
<p>Odpowiedz TX-AH: <strong id="halow-mode">ODCZYTUJE...</strong></p>
<button onclick="readMode()" type="button">Odczytaj tryb TX-AH</button>
<p class="muted">Wybierz role; nie myl jej z siecia 2,4 GHz THaLow-Panel.</p>
<select id="mode"><option value="">Bez zmiany</option><option value="STA">STA</option><option value="AP">AP</option></select>
<button onclick="setMode()" type="button">Ustaw tryb</button><p class="muted" id="modeinfo"></p></section>
<section class="card" style="margin-top:16px"><h2>HaLow: połączenie i parowanie</h2>
<p class="muted">Sterowanie radiem TX-AH 868 MHz. Każda płytka ma osobny panel. Na pierwszej ustaw AP, na drugiej STA.</p>
<p>Odczytany tryb TX-AH: <strong id="halow-active">---</strong><br>
Stan łącza: <strong id="link-state">---</strong><br>
Ostatnia akcja parowania: <strong id="pair-action">---</strong><br>
Zdarzenie TX-AH: <strong id="pair-event">---</strong></p>
<button type="button" onclick="pairing('pair_start')">Rozpocznij parowanie</button>
<button type="button" onclick="pairing('pair_stop')">Zakończ parowanie</button>
<button type="button" onclick="refreshStatusAndMode()">Sprawdź połączenie</button>
<p class="muted">Na obu płytkach kliknij „Rozpocznij parowanie”. Po komunikacie PAIR SUCCESS kliknij na obu „Zakończ parowanie”. Dopiero potem sprawdź stan CONNECTED. Samo OK oznacza tylko przyjęcie polecenia.</p>
<p id="pair-result" class="warn"></p>
<h3>Aktualne urządzenia połączone</h3><button onclick="readPeers()">Odczytaj MAC i stan klientów</button>
<pre id="peers">Brak aktualnego odczytu.</pre></section>
<section class="card" style="margin-top:16px"><h2>Wybór sieci HaLow (STA)</h2>
<p class="muted">Skanowanie może chwilowo przerwać połączenie. Widoczne mogą być tylko AP z ustawionym SSID. Nie rozpoczyna automatycznego parowania.</p>
<button onclick="scanNetworks()" id="scan-button">Skanuj sieci HaLow</button>
<button onclick="readScanList()">Odczytaj wyniki skanowania</button>
<select id="networks" onchange="chooseNetwork()"><option value="">Wybierz wykryte SSID</option></select>
<pre id="scan-results">Brak skanowania.</pre>
<p class="muted">Wybór ustawia proponowane SSID w polu poniżej. Jeśli firmware zwróci nieznany format, przepisz SSID z surowej odpowiedzi. Samo SSID nie blokuje połączenia do konkretnego MAC.</p>
</section>
<section class="card" style="margin-top:16px"><h2>Parametry radia TX-AH</h2>
<p class="muted">Rzeczywiste odpowiedzi modułu. Hasło HaLow nie jest odczytywane ani wyświetlane.</p>
<button type="button" onclick="readDiagnostics()">Odczytaj wszystkie parametry</button>
<pre id="diag">Kliknij przycisk, aby odczytać MODE, CONN_STATE, RSSI, WNBCFG, SSID, BSS_BW, CHAN_LIST, KEYMGMT, VERSION i MAC.</pre>
<h3>Ustaw nazwę sieci HaLow (SSID)</h3>
<input id="hssid" maxlength="31" placeholder="Nazwa HaLow, maks. 31 znaków" autocomplete="off">
<button type="button" onclick="setHalowParam('ssid')">Zapisz SSID</button>
<button type="button" onclick="readRadioSettings()">Odczytaj ustawienia</button>
<h3>Klucz WPA-PSK HaLow</h3>
<input id="hkey" type="password" maxlength="64" placeholder="64 znaki HEX" autocomplete="new-password">
<button type="button" onclick="applyKey()">Zapisz klucz WPA-PSK</button>
<p class="muted">TX-AH 1.x wymaga 64 znaków szesnastkowych. Ustaw ten sam klucz na AP i STA. Zmiana może zerwać aktualne połączenie; nie jest to hasło Wi-Fi ESP32.</p>
<h3>Częstotliwość środkowa / lista kanałów</h3>
<input id="hchan" inputmode="decimal" placeholder="np. 866 lub 866,867" maxlength="100">
<button type="button" onclick="setHalowParam('chan')">Zapisz listę częstotliwości</button>
<p class="muted">Podaj MHz (ułamki z kropką, przecinek rozdziela pozycje). Tylko częstotliwości zgodne z wersją modułu i lokalnymi przepisami. Nie zmieniaj działającego połączenia bez potrzeby.</p>
<h3>Szerokość kanału BSS_BW</h3>
<select id="hbw"><option value="1">1 MHz</option><option value="2">2 MHz</option><option value="4">4 MHz</option><option value="8">8 MHz</option></select>
<button type="button" onclick="setHalowParam('bw')">Ustaw na module</button>
<p class="muted">BSS_BW i CHAN_LIST muszą być zgodne po obu stronach. Nie zmieniaj częstotliwości bez sprawdzenia wariantu radiowego i lokalnych wymagań prawnych. Odczyt CHAN_LIST pokazuje konfigurację, nie pomiar aktywnego kanału podczas automatycznego wyboru.</p>
<p id="halow-param-result" class="warn"></p>
</section>
<section class="card" style="margin-top:16px"><h2>Aktualizacja przez WWW (OTA)</h2>
<p>Po wykonaniu kopii fabrycznego firmware ESP32-S3 możesz wgrać <b>skompilowany plik firmware.bin</b> bez USB.</p>
<form action="/update" method="POST" enctype="multipart/form-data"><input type="file" name="firmware" accept=".bin" required> <button type="submit">Aktualizuj ESP32-S3</button></form></section>
<p class="foot">Port Ethernet RJ45 i siec Wi-Fi HaLow sa obsługiwane przez oddzielny firmware TX-AH (bridge). Ten panel dziala przez Wi-Fi 2,4 GHz ESP32-S3 pod http://192.168.4.1. microSD jest wylaczone z powodu TFT bez CS.</p>
<script>
async function status(){try{const r=await fetch('/api/status',{cache:'no-store'}); const x=await r.json();
const put=(id,t)=>document.getElementById(id).textContent=t;
put('board-id',x.board_id||'---');
put('ah',!x.radio?'Brak odpowiedzi':x.connected?'POLACZONY':'Rozlaczony');
put('halow-active',x.halow_mode||'---');put('link-state',x.connected?'CONNECTED':'DISCONNECTED / NIEPOTWIERDZONE');put('pair-action',x.pair_action||'---');put('pair-event',x.pair_event||'---');
put('rssi',x.rssi||'---');
const m=(x.rssi||'').match(/-?\d+/);let bar=document.getElementById('rssi-bar');bar.value=x.connected&&m?Math.max(0,Math.min(100,(Number(m[0])+100)*2)):0; put('cam',x.camera?'GOTOWA':'BRAK'); put('bat',x.battery_adc+' ADC');
put('home-status',x.wifi_connected?('POŁĄCZONY: '+x.wifi_ssid):(x.wifi_connecting?'ŁĄCZENIE...':'BRAK POŁĄCZENIA'));
put('home-ip',x.wifi_connected?x.wifi_ip:'---'); put('home-note',x.wifi_note||'');}catch(e){}}
async function radioQuery(id){
  const r=await fetch('/api/halow/query?item='+encodeURIComponent(id),{cache:'no-store'});
  const text=await r.text();
  if(!r.ok) throw Error(text);
  return text.trim()||'(pusta odpowiedź)';
}
function radioField(raw,field){
 const m=raw.match(new RegExp('^\\+'+field+'[ \\t]*:[ \\t]*([^\\r\\n]*)','im'));return m?m[1].trim():null;
}
function updateRadioField(id,raw){
 if(id==='ssid'){const v=radioField(raw,'SSID');if(v===null)throw Error('Brak pola SSID');if(v!==null){document.getElementById('actual-ssid').textContent=v||'(puste / parowanie MAC)';const input=document.getElementById('hssid');if(document.activeElement!==input&&!input.dataset.dirty)input.value=v;}}
 if(id==='bw'){const v=radioField(raw,'BSS_BW');if(v===null)throw Error('Brak pola BSS_BW');if(v!==null){document.getElementById('actual-bw').textContent=v;const n=v.match(/^([1248])/);if(n)document.getElementById('hbw').value=n[1];}}
 if(id==='chan'){const v=radioField(raw,'CHAN_LIST');if(v===null)throw Error('Brak pola CHAN_LIST');if(v!==null){const list=v.split(',').map(x=>x.trim()).filter(x=>/^\d+$/.test(x)).map(x=>String(Number(x)/10));document.getElementById('actual-freq').textContent=list.length?list.join(', ')+' MHz':v||'Brak listy';const input=document.getElementById('hchan');if(!input.dataset.dirty&&document.activeElement!==input)input.value=list.join(',');}}
}
async function readRadioSettings(){
 for(const id of ['ssid','bw','chan']){try{updateRadioField(id,await radioQuery(id));}catch(e){const target={ssid:'actual-ssid',bw:'actual-bw',chan:'actual-freq'}[id];document.getElementById(target).textContent='BŁĄD ODCZYTU';}}
}
async function readPeers(){
 const el=document.getElementById('peers');
 try{const raw=await radioQuery('cfg');const lines=raw.split(/\r?\n/);const peers=lines.filter(x=>/STA\d+\s*:/i.test(x));el.textContent=peers.length?peers.join('\n'):'Brak wpisów STA w odpowiedzi.\n'+raw;}
 catch(e){el.textContent='BŁĄD: '+e.message;}
}
function parseScanSSIDs(raw){
 const names=new Set();
 // Nie zgadujemy kolumn bez udokumentowanego formatu odpowiedzi.
 for(const line of raw.split(/\r?\n/)){
   const m=line.match(/(?:^|[\s,])ssid\s*[:=]\s*(?:"([^"]+)"|([^,;\s]+))/i);
   if(m){const name=(m[1]||m[2]||'').trim();if(/^[!-~]{1,31}$/.test(name)&&!/[,";\\]/.test(name))names.add(name);}
 }
 return [...names];
}
async function readScanList(){
 const el=document.getElementById('scan-results');const select=document.getElementById('networks');
 try{const raw=await radioQuery('scanlist');el.textContent=raw;select.replaceChildren(new Option('Wybierz wykryte SSID',''));for(const n of parseScanSSIDs(raw))select.add(new Option(n,n));if(select.options.length===1)el.textContent+='\nNie rozpoznano etykiet SSID. Sprawdź surowy wynik; możesz wpisać SSID ręcznie.';}
 catch(e){el.textContent='BŁĄD: '+e.message;}
}
function chooseNetwork(){const v=document.getElementById('networks').value;if(v){const f=document.getElementById('hssid');f.value=v;f.dataset.dirty='1';}}
async function scanNetworks(){
 if(!confirm('Skanować sieci HaLow? Może chwilowo przerwać działający most.'))return;
 const b=document.getElementById('scan-button');const el=document.getElementById('scan-results');b.disabled=true;el.textContent='Skanowanie TX-AH...';
 try{await runHalow('scan');await new Promise(r=>setTimeout(r,4500));await readScanList();}
 catch(e){el.textContent='BŁĄD: '+e.message;}finally{b.disabled=false;}
}
async function applyKey(){
 const k=document.getElementById('hkey'),el=document.getElementById('halow-param-result');
 if(!/^[a-fA-F0-9]{64}$/.test(k.value)){el.textContent='Wpisz dokładnie 64 znaki HEX.';return;}
 if(!confirm('Ustawić nowy klucz WPA-PSK? Może rozłączyć radio.'))return;
 try{el.textContent=await runHalow('key',k.value);}catch(e){el.textContent='BŁĄD: '+e.message;}finally{k.value='';}
}
async function readDiagnostics(){
 const el=document.getElementById('diag');el.textContent='Pobieranie odpowiedzi TX-AH...';
 let out='';
 for(const item of ['mode','conn','rssi','cfg','ssid','bw','chan','security','version','mac']){
   try{const raw=await radioQuery(item);updateRadioField(item,raw);out += '['+item.toUpperCase()+']\n'+raw+'\n\n';}
   catch(e){out += '['+item.toUpperCase()+'] BLAD: '+e.message+'\n\n';}
   el.textContent=out;
 }
 await refreshStatusAndMode();
}
async function runHalow(op,arg){
 const form=new URLSearchParams({op});if(arg!==undefined) form.set('value',arg);
 const r=await fetch('/api/halow/control',{method:'POST',body:form});
 const msg=await r.text();if(!r.ok) throw Error(msg);
 return msg;
}
async function pairing(op){
 if(!confirm(op==='pair_start'?'Rozpocząć parowanie TX-AH na tej płytce?':'Zakończyć parowanie TX-AH na tej płytce?'))return;
 const el=document.getElementById('pair-result');el.textContent='Wysyłam polecenie...';
 try{el.textContent=await runHalow(op);}
 catch(e){el.textContent='BŁĄD: '+e.message;}
 await refreshStatusAndMode();
}
async function setHalowParam(type){
 const input=document.getElementById({ssid:'hssid',bw:'hbw',chan:'hchan'}[type]);
 const val=input.value.trim();
 if(!confirm('Zmienić '+type+' TX-AH na '+val+'? Może to rozłączyć radio.'))return;
 const el=document.getElementById('halow-param-result');
 try{el.textContent=await runHalow(type,val);delete input.dataset.dirty;await readRadioSettings();}
 catch(e){el.textContent='BŁĄD: '+e.message;}
}
async function refreshStatusAndMode(){await status();await readMode();await readRadioSettings();await readPeers();}
function shot(){document.getElementById('image').src='/capture.jpg?t='+Date.now()}
async function readMode(){
 const el=document.getElementById('halow-mode');
 try{
  const r=await fetch('/api/halow/mode',{cache:'no-store'});
  const t=(await r.text()).trim();
  el.textContent=r.ok?(t||'Pusta odpowiedz'):'BLAD: '+t;
 }catch(e){el.textContent='Blad komunikacji z panelem';}
}
async function setMode(){const v=document.getElementById('mode').value;if(!v)return;
if(!confirm('Zmienić tryb modułu HaLow na '+v+'? Może to zerwać bieżące połączenie.'))return;
try{
 const r=await fetch('/api/halow/mode',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:'mode='+encodeURIComponent(v)});
 document.getElementById('modeinfo').textContent=await r.text();
 await readMode();
 status();
}catch(e){document.getElementById('modeinfo').textContent='Brak komunikacji z panelem';}
}
async function joinHome(e){e.preventDefault();const f=document.getElementById('home-form');
const form=new URLSearchParams(new FormData(f));
const r=await fetch('/api/wifi/connect',{method:'POST',body:form});
const msg=await r.text();document.getElementById('home-note').textContent=msg;f.elements.password.value='';status();}
async function forgetHome(){if(!confirm('Usunąć zapisane dane domowej sieci Wi-Fi?'))return;
const r=await fetch('/api/wifi/forget',{method:'POST'});
document.getElementById('home-note').textContent=await r.text();status();}
for(const id of ['hssid','hchan'])document.getElementById(id).addEventListener('input',e=>e.target.dataset.dirty='1');
status();readMode();readRadioSettings();readPeers();setInterval(status,4500);
</script></main></body></html>
)HTML";

bool requireAuth() {
  if (web.authenticate(PANEL_ADMIN_USER, PANEL_ADMIN_PASS)) return true;
  web.requestAuthentication();
  return false;
}

bool radioLine(const String &src, const String &token) {
  int pos=0;
  while(pos<(int)src.length()){
    int nl=src.indexOf('\n',pos);
    if(nl<0) nl=src.length();
    String line=src.substring(pos,nl);line.trim();
    if(line==token)return true;
    pos=nl+1;
  }
  return false;
}
bool radioError(const String &src) {
  return radioLine(src,"ERROR") || src.startsWith("ERROR ") || src.indexOf("\nERROR ")>=0;
}
String queryRadio(const String &command, unsigned long timeoutMs = 900) {
  // Odpowiedzi TX-AH moga byc rozne dla roznych wersji firmware.
  String pendingText;
  while (radio.available() && pendingText.length() < 256) {
    pendingText += char(radio.read());
  }
  if (pendingText.indexOf("PAIR SUCCESS") >= 0) halowPairEvent = "PAIR SUCCESS";
  if (pendingText.indexOf("PAIR FAIL") >= 0) halowPairEvent = "PAIR FAIL";
  radio.print(command);
  radio.print("\r\n");
  String result;
  result.reserve(320);
  const unsigned long start = millis();
  while ((millis() - start) < timeoutMs) {
    while (radio.available()) {
      int v = radio.read();
      if (v >= 0 && result.length() < 8192) result += char(v);
    }
    if (radioLine(result,"OK") || radioError(result) ||
        (command == "AT+CONN_STATE" && (radioLine(result,"+CONNECTED") || radioLine(result,"+DISCONNECT")))) break;
    delay(2);
  }
  if (result.indexOf("PAIR SUCCESS") >= 0) halowPairEvent = "PAIR SUCCESS";
  if (result.indexOf("PAIR FAIL") >= 0) halowPairEvent = "PAIR FAIL";
  if (!command.startsWith("AT+PSK=")) latestRadioResponse = result;
  return result;
}

String trimRadioResult(String s) { s.trim();  return s; }

String parseHalowMode(String raw) {
  raw.toUpperCase();
  if (raw.indexOf("APSTA") >= 0) return "APSTA";
  // Analizujemy odpowiedz z AT+MODE?, nie echo ustawiania.
  if (raw.indexOf("STA") >= 0) return "STA";
  if (raw.indexOf("AP") >= 0) return "AP";
  if (raw.indexOf("GROUP") >= 0) return "GROUP";
  return "NIEPOTWIERDZONY";
}

void pollMode() {
  String response = queryRadio("AT+MODE?", 1400);
  if (response.isEmpty() || response.indexOf("ERROR") >= 0) {
    halowMode = "BRAK ODCZYTU";
    halowModeRaw = response.isEmpty() ? "(brak odpowiedzi)" : response;
    return;
  }
  halowModeRaw = trimRadioResult(response);
  halowMode = parseHalowMode(response);
}

void pollRadio() {
  String state = queryRadio("AT+CONN_STATE");
  radioResponding = state.length() > 0;
  radioConnected = state.indexOf("+CONNECTED") >= 0;
  if (radioConnected) {
    String response = queryRadio("AT+RSSI=1");
    // Zachowujemy tekst zamiast zgadywac jego format/liczbe dBm.
    int i = response.lastIndexOf("+RSSI");
    if (i < 0) i = response.indexOf("RSSI");
    if (i >= 0) {
      int colon = response.indexOf(':', i);
      if (colon < 0) colon = response.indexOf('=', i);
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
  body += ",\"board_id\":\"" + jsonEscape(WiFi.macAddress()) + "\"";
  body += ",\"connected\":";
  body += radioConnected ? "true" : "false";
  body += ",\"camera\":";
  body += cameraReady ? "true" : "false";
  body += ",\"battery_adc\":";
  body += String(batteryAdc);
  body += ",\"halow_mode\":\"" + jsonEscape(halowMode) + "\"";
  body += ",\"pair_action\":\"" + jsonEscape(lastPairAction) + "\"";
  body += ",\"pair_event\":\"" + jsonEscape(halowPairEvent) + "\"";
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

void handleModeRead() {
  if (!requireAuth()) return;
  String response = queryRadio("AT+MODE?", 1400);
  response.trim();
  if (response.isEmpty()) {
    web.send(504, "text/plain; charset=utf-8", "Brak odpowiedzi TX-AH na AT+MODE?. Sprawdz UART / tryb plytki.");
  } else if (response.indexOf("ERROR") >= 0) {
    web.send(502, "text/plain; charset=utf-8", String("TX-AH zwrocil blad: ") + response);
  } else {
    halowModeRaw = response;
    halowMode = parseHalowMode(response);
    web.send(200, "text/plain; charset=utf-8", response);
  }
}

void handleMode() {
  if (!requireAuth()) return;
  String mode = web.arg("mode");
  if (mode != "STA" && mode != "AP") {
    web.send(400, "text/plain", "Wybierz STA albo AP.");
    return;
  }
  String response = queryRadio(String("AT+MODE=") + mode, 1400);
  response.trim();
  if (response.indexOf("ERROR") >= 0 || response.indexOf("OK") < 0) {
    web.send(502, "text/plain; charset=utf-8", String("Nie potwierdzono zmiany trybu. Odpowiedz TX-AH: ") + (response.isEmpty() ? String("(brak)") : response));
    return;
  }
  // Samo OK potwierdza przyjecie polecenia, nie stan po restarcie.
  String actual = queryRadio("AT+MODE?", 1400);
  actual.trim();
  if (!actual.isEmpty() && actual.indexOf("ERROR") < 0) {
    halowModeRaw = actual;
    halowMode = parseHalowMode(actual);
  }
  web.send(200, "text/plain; charset=utf-8", String("Polecenie zaakceptowane. Odczyt AT+MODE?: ") + (actual.isEmpty() ? String("brak odpowiedzi") : actual));
}

// Allowlist query: no arbitrary AT commands from a browser.
String radioQueryByItem(String id) {
  if (id == "mode") return "AT+MODE?";
  if (id == "conn") return "AT+CONN_STATE";
  if (id == "rssi") return "AT+RSSI?";
  if (id == "cfg") return "AT+WNBCFG";
  if (id == "ssid") return "AT+SSID?";
  if (id == "scanlist") return "AT+BSSLIST";
  if (id == "bw") return "AT+BSS_BW?";
  if (id == "chan") return "AT+CHAN_LIST?";
  if (id == "security") return "AT+KEYMGMT?";
  if (id == "version") return "AT+VERSION=?";
  if (id == "mac") return "AT+MAC_ADDR=?";
  return "";
}

String redactSensitiveRadioInfo(const String &src) {
  String output;
  int pos = 0;
  while (pos < (int)src.length()) {
    int nl = src.indexOf('\n', pos);
    if (nl < 0) nl = (int)src.length();
    String line = src.substring(pos, nl);
    String upper = line; upper.toUpperCase();
    if (upper.indexOf("PSK") >= 0 || upper.indexOf("PASSWORD") >= 0 || upper.indexOf("PASSWD") >= 0 || upper.indexOf("PASS:") >= 0) {
      output += "[DANE HASLA UKRYTE]";
    } else output += line;
    if (nl < (int)src.length()) output += '\n';
    pos = nl + 1;
  }
  return output;
}

void handleRadioQuery() {
  if (!requireAuth()) return;
  String command = radioQueryByItem(web.arg("item"));
  if (command.isEmpty()) { web.send(400, "text/plain; charset=utf-8", "Nieznany parametr odczytu."); return; }
  if (scanPending && millis()-scanStartedAt<4000) {web.send(409,"text/plain; charset=utf-8","Skanowanie w toku; spróbuj po kilku sekundach.");return;}
  if (command=="AT+BSSLIST") scanPending=false;
  String response = trimRadioResult(queryRadio(command, command=="AT+BSSLIST"?4500:1600));
  if (response.isEmpty()) { web.send(504, "text/plain; charset=utf-8", "Modul TX-AH nie odpowiada na " + command); return; }
  if (radioError(response)) { web.send(502, "text/plain; charset=utf-8", response); return; }
  if (command == "AT+MODE?") { halowModeRaw = response; halowMode = parseHalowMode(response); }
  if (command == "AT+WNBCFG") response = redactSensitiveRadioInfo(response);
  web.send(200, "text/plain; charset=utf-8", response);
}

bool validSSID(const String &value) {
  if (value.isEmpty() || value.length() >= 32) return false;
  for (size_t i = 0; i < value.length(); i++) {
    unsigned char c = (unsigned char)value[i];
    if (c < 33 || c > 126 || c == ',' || c == ';' || c == '"' || c == '\\') return false;
  }
  return true; // tylko drukowalne ASCII bez separatorow AT i spacji
}

bool validHexKey(const String &value) {
  if(value.length()!=64)return false;
  for(size_t i=0;i<value.length();i++){char c=value[i];if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F')))return false;}
  return true;
}
String channelUnits(String value) {
  String out;int start=0,count=0;
  while(start<(int)value.length()){
    int end=value.indexOf(',',start);if(end<0)end=value.length();
    String x=value.substring(start,end);x.trim();
    int dot=x.indexOf('.');int n=dot<0?x.length():dot;
    if(n!=3||(dot>=0&&(int)x.length()!=dot+2))return "";
    for(size_t i=0;i<x.length();i++)if((int)i!=dot&&(x[i]<'0'||x[i]>'9'))return "";
    int f=x.substring(0,n).toInt()*10+(dot<0?0:x[dot+1]-'0');
    // Zakres syntaktyczny; to nie potwierdzenie zgodności RF ani przepisów.
    if(f<7300||f>9500||++count>16)return "";
    if(out.length())out+=',';
    out+=String(f);
    if(end==(int)value.length())break;
    start=end+1;if(start==(int)value.length())return "";
  }
  return out;
}
void handleRadioControl() {
  if (!requireAuth()) return;
  const String op = web.arg("op");
  String value = web.arg("value");
  String command;
  if (scanPending && millis()-scanStartedAt<4000) {web.send(409,"text/plain; charset=utf-8","Skanowanie w toku.");return;}
  if(op=="scan"){
    String mode=queryRadio("AT+MODE?",1400);
    String upperMode=mode;upperMode.toUpperCase();
    if(radioError(mode)||!radioLine(upperMode,"+MODE:STA")){web.send(409,"text/plain; charset=utf-8","Skanowanie dostępne tylko w trybie STA.");return;}
    command="AT+SCAN_AP=2";
  }
  else if(op=="key"){
    if(!validHexKey(value)){web.send(400,"text/plain; charset=utf-8","Klucz musi mieć 64 znaki HEX.");return;}
    String keyResp=queryRadio("AT+PSK="+value,1800);
    if(!radioLine(keyResp,"OK")||radioError(keyResp)){web.send(502,"text/plain; charset=utf-8","TX-AH nie potwierdził klucza.");return;}
    String sec=queryRadio("AT+KEYMGMT=WPA-PSK",1800);
    if(!radioLine(sec,"OK")||radioError(sec)){web.send(502,"text/plain; charset=utf-8","Klucz przyjęty, ale nie potwierdzono WPA-PSK.");return;}
    radioConnected=false;
    web.send(200,"text/plain; charset=utf-8","Klucz przyjęty; WPA-PSK przyjęte. Sprawdź stan połączenia.");return;
  }
  else if(op=="chan"){
    String units=channelUnits(value);
    if(units.isEmpty()){web.send(400,"text/plain; charset=utf-8","Nieprawidłowa lista MHz.");return;}
    command="AT+CHAN_LIST="+units;
  }
  else if (op == "pair_start") command = "AT+PAIR=1";
  else if (op == "pair_stop") command = "AT+PAIR=0";
  else if (op == "ap") command = "AT+MODE=AP";
  else if (op == "sta") command = "AT+MODE=STA";
  else if (op == "ssid" && validSSID(value)) command = "AT+SSID=" + value;
  else if (op == "bw" && (value == "1" || value == "2" || value == "4" || value == "8")) command = "AT+BSS_BW=" + value;
  else { web.send(400, "text/plain; charset=utf-8", "Bledne polecenie lub parametr. SSID: 1-31 znakow ASCII bez spacji."); return; }

  if(op=="pair_start")halowPairEvent="Oczekiwanie na PAIR SUCCESS";
  String response = trimRadioResult(queryRadio(command, op=="scan"?5000:1800));
  if (response.isEmpty() || radioError(response) || !radioLine(response,"OK")) {
    web.send(502, "text/plain; charset=utf-8", "Nie potwierdzono komendy " + command + ": " + (response.isEmpty() ? "(brak odpowiedzi)" : response));
    return;
  }
  if (op=="scan"){scanStartedAt=millis();scanPending=true;}
  if (op == "pair_start") { lastPairAction = "START wyslany"; }
  if(op=="ssid" || op=="chan" || op=="bw"){
    String readback=trimRadioResult(queryRadio(op=="ssid"?"AT+SSID?":op=="chan"?"AT+CHAN_LIST?":"AT+BSS_BW?",1800));
    radioConnected=false;
    web.send(200,"text/plain; charset=utf-8","Polecenie zaakceptowane; rzeczywisty odczyt:\n"+readback);return;
  }
  if (op == "pair_stop") lastPairAction = "STOP wyslany";
  if (op == "ap" || op == "sta") pollMode();
  if (op == "pair_stop") { radioConnected = false; } // potwierdzenie dopiero przez CONN_STATE
  web.send(200, "text/plain; charset=utf-8", "TX-AH przyjal: " + command + "\n" + response + "\nStan po zmianie potwierdz przez odczyt.");
}

void setupWeb() {
  web.on("/", HTTP_GET, []() {
    if (!requireAuth()) return;
    web.send_P(200, "text/html; charset=utf-8", PAGE);
  });
  web.on("/api/status", HTTP_GET, handleStatus);
  web.on("/capture.jpg", HTTP_GET, handleCapture);
  web.on("/api/halow/mode", HTTP_GET, handleModeRead);
  web.on("/api/halow/mode", HTTP_POST, handleMode);
  web.on("/api/halow/query", HTTP_GET, handleRadioQuery);
  web.on("/api/halow/control", HTTP_POST, handleRadioControl);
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
  pollMode();
  drawPanel();
}

void loop() {
  web.handleClient();
  // Zachowaj asynchroniczny komunikat parowania, ktory TX-AH moze
  // przeslac miedzy kolejnymi zapytaniami AT.
  static String asyncRadio;
  while (radio.available()) {
    char c = (char)radio.read();
    if (c == '\n' || c == '\r') {
      asyncRadio.trim();
      if (asyncRadio.indexOf("PAIR SUCCESS") >= 0) halowPairEvent = "PAIR SUCCESS";
      if (asyncRadio.indexOf("PAIR FAIL") >= 0) halowPairEvent = "PAIR FAIL";
      asyncRadio = "";
    } else if (asyncRadio.length() < 200) asyncRadio += c;
  }
  checkHomeConnection();
  if (scanPending && millis()-scanStartedAt>15000) scanPending=false;
  if (!scanPending && millis() - lastStatusPoll >= 6000) {
    lastStatusPoll = millis();
    pollRadio();
  }
  if (!scanPending && millis() - lastModePoll >= 14000) {
    lastModePoll = millis();
    pollMode();
  }
  if (millis() - lastDraw >= 3000) {
    lastDraw = millis();
    drawPanel();
  }
  delay(3);
}
