// T-HaLow REV. P.3 — TX-AH SSID, scan, channel, peer diagnostics — 2026-12-31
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
long trafficTxBps=-1,trafficRxBps=-1;
unsigned long trafficTxMillis=0,trafficRxMillis=0;
const unsigned long TRAFFIC_MAX_AGE=20000;
int batteryAdc = -1;
uint32_t batteryAdcMv=0;
float batteryScale=0.0f;
Preferences batteryPrefs;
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
<title>T-HaLow · REV. P.3</title><style>
:root{color-scheme:dark;font-family:system-ui,-apple-system,Segoe UI,sans-serif;--bg:#0b1524;--card:#15283c;--line:#29465e;--muted:#a1b8c9;--accent:#67dcff}*{box-sizing:border-box}body{margin:0;background:var(--bg);color:#e5f5ff}main{max-width:980px;margin:auto;padding:20px}header{display:flex;justify-content:space-between;align-items:center;gap:12px;padding:4px 0 16px}h1{font-size:23px;margin:0}h2{font-size:19px;margin:0 0 14px}h3{font-size:14px;margin:0 0 8px}small,.muted{color:var(--muted)}p{margin:10px 0;line-height:1.45}nav{display:flex;gap:6px;flex-wrap:wrap;border-bottom:1px solid var(--line);padding-bottom:10px;margin-bottom:16px}nav button{background:transparent;color:var(--muted);margin:0;padding:9px 13px}nav button.active{background:#23435b;color:#fff}.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(170px,1fr));gap:12px}.card{background:var(--card);border:1px solid var(--line);border-radius:13px;padding:16px;margin-bottom:12px}.grid .card{margin-bottom:0}.value{font-size:24px;font-weight:650;margin-top:8px;color:var(--accent);overflow-wrap:anywhere}.sub{color:var(--muted);font-size:13px;margin-top:5px}.actions{display:flex;gap:8px;align-items:center;flex-wrap:wrap}button{border:0;border-radius:8px;background:#23b9df;color:#061722;padding:10px 14px;font-weight:700;cursor:pointer}button.secondary{color:#d8eaf5;background:#29445a}button:disabled{opacity:.5;cursor:wait}input,select{font-size:15px;padding:10px;border-radius:8px;background:#0b1524;color:#e5f5ff;border:1px solid #446075;max-width:100%}input[type=text],input[type=password]{width:min(100%,360px)}.formrow{border-top:1px solid var(--line);padding:15px 0}.formrow:first-of-type{border-top:0}.feedback{min-height:20px;font-size:13px;white-space:pre-wrap;overflow-wrap:anywhere;color:#b8d7e8;margin:7px 0 0}.good{color:#8bf9a9}.warn{color:#ffc479}.bad{color:#ffa3a3}pre{white-space:pre-wrap;overflow-wrap:anywhere;background:#081324;border:1px solid var(--line);padding:12px;border-radius:8px;font-size:12px;line-height:1.5}details{margin-top:12px}summary{cursor:pointer;color:var(--muted)}[hidden]{display:none!important}.bars{height:30px;display:flex;align-items:flex-end;gap:5px;margin:9px 0 0}.bars i{display:block;width:12%;max-width:24px;border-radius:3px;background:#355169}.bars i.on{background:#55da9a}.bars i:nth-child(1){height:25%}.bars i:nth-child(2){height:42%}.bars i:nth-child(3){height:60%}.bars i:nth-child(4){height:80%}.bars i:nth-child(5){height:100%}.row{display:flex;justify-content:space-between;gap:12px;align-items:center;flex-wrap:wrap}.spaced{margin-top:12px}img{display:block;max-width:100%;border-radius:10px}label{display:block;margin:10px 0 5px}a{color:var(--accent)}@media(max-width:520px){main{padding:12px}.grid{grid-template-columns:1fr 1fr}.value{font-size:20px}nav button{font-size:12px;padding:8px 9px}}
</style></head><body><main>
<header><div><h1>T-HaLow · Control REV. P.3</h1><small>ESP32-S3 · ID: <b id="board-id">---</b></small></div><small id="live-status" aria-live="polite">Łączenie…</small></header>
<nav aria-label="Sekcje panelu">
<button class="active" data-tab="overview" onclick="showTab('overview')">Stan</button>
<button data-tab="radio" onclick="showTab('radio')">Radio</button>
<button data-tab="networks-tab" onclick="showTab('networks-tab')">Sieci / parowanie</button>
<button data-tab="esp" onclick="showTab('esp')">ESP32 / kamera</button>
<button data-tab="diagnostics" onclick="showTab('diagnostics')">Diagnostyka</button>
<button data-tab="ota" onclick="showTab('ota')">OTA</button>
</nav>
<section id="overview" class="tab">
<div class="grid">
<div class="card"><small>Połączenie HaLow</small><div class="value" id="ah">---</div><div class="sub">Tryb: <b id="halow-active">---</b></div></div>
<div class="card"><small>Siła sygnału RSSI</small><div class="value" id="rssi">---</div><div class="bars" id="rssi-bars" aria-label="Siła sygnału"><i></i><i></i><i></i><i></i><i></i></div></div>
<div class="card"><small>SSID</small><div class="value" id="actual-ssid">---</div><div class="sub" id="ssid-note"></div></div>
<div class="card"><small>Częstotliwości skonfigurowane</small><div class="value" id="actual-freq">---</div><div class="sub">Szerokość kanału: <b id="actual-bw">---</b></div></div>
</div>
<div class="card spaced"><div class="row"><h2>Bieżący ruch HaLow</h2><small id="traffic-status">Oczekiwanie na raport radia</small></div><div class="grid"><div><small>TX · wysyłanie</small><div class="value" id="traffic-tx">---</div></div><div><small>RX · odbieranie</small><div class="value" id="traffic-rx">---</div></div></div><p class="sub">Odczyt przepływności z raportów TX-AH, nie maksymalna przepustowość mostu.</p></div>
<div class="card spaced"><div class="row"><div><small>Akumulator 18650</small><div class="value" id="battery-level">---</div><div class="sub" id="battery-voltage">Wymaga kalibracji</div></div><div style="width:min(230px,100%)"><progress id="battery-bar" max="100" value="0" style="width:100%;height:18px;accent-color:#55da9a" hidden></progress><button class="secondary" onclick="showTab('diagnostics')">Kalibracja baterii</button></div></div></div>
<div class="card spaced"><div class="row"><h2>Połączone urządzenia</h2><button class="secondary" onclick="refreshStatusAndMode()">Odśwież stan</button></div><div id="peer-summary" class="muted">Odczyt MAC…</div><small id="link-state"></small></div>
</section>
<section id="radio" class="tab" hidden>
<div class="card"><div class="row"><h2>Konfiguracja TX-AH</h2><button class="secondary" id="read-all-settings" onclick="readRadioSettings(true)">Odczytaj ustawienia</button></div><p id="settings-status" class="feedback" aria-live="polite"></p>
<div class="formrow"><h3>Tryb pracy</h3><div class="sub">Odczyt: <b id="halow-mode">---</b></div><div class="actions"><select id="mode"><option value="">Wybierz tryb</option><option value="STA">STA</option><option value="AP">AP</option></select><button onclick="setMode()">Ustaw</button><button class="secondary" onclick="readMode()">Odczytaj</button></div><p class="feedback" id="modeinfo"></p></div>
<div class="formrow"><h3>Nazwa sieci HaLow (SSID)</h3><p class="sub">Aktualnie w TX-AH: <b id="ssid-current">---</b></p><div class="actions"><input id="hssid" type="text" maxlength="31" placeholder="Nazwa sieci" autocomplete="off"><button onclick="setHalowParam('ssid')">Zapisz SSID</button><button id="read-ssid" class="secondary" onclick="readSingleSetting('ssid',true)">Odczytaj SSID</button></div><p id="ssid-result" class="feedback" aria-live="polite"></p></div>
<div class="formrow"><h3>Częstotliwość środkowa / lista</h3><p class="sub">Aktualna konfiguracja: <b id="chan-current">---</b></p><div class="actions"><select id="freq-preset" onchange="chooseFrequency()"><option value="">Wybierz częstotliwość</option><option value="866">866 MHz</option><option value="868">868 MHz</option><option value="869">869 MHz</option><option value="900">900 MHz</option><option value="custom">Inna / lista</option></select><input id="hchan" type="text" inputmode="decimal" maxlength="100" placeholder="MHz, np. 866" hidden><button onclick="setHalowParam('chan')">Zapisz częstotliwość</button><button class="secondary" onclick="readSingleSetting('chan',true)">Odczytaj</button></div><p id="chan-result" class="feedback"></p><small>Wybór nie potwierdza obsługi przez sprzęt ani dopuszczenia częstotliwości w danym kraju. Ustawiaj wyłącznie zgodnie z wariantem urządzenia i przepisami.</small></div>
<div class="formrow"><h3>Szerokość kanału</h3><p class="sub">Odczyt: <b id="bw-current">---</b></p><div class="actions"><select id="hbw"><option value="">Wybierz szerokość</option><option value="1">1 MHz</option><option value="2">2 MHz</option><option value="4">4 MHz</option><option value="8">8 MHz</option></select><button onclick="setHalowParam('bw')">Zapisz szerokość</button><button class="secondary" onclick="readSingleSetting('bw',true)">Odczytaj</button></div><p id="bw-result" class="feedback"></p></div>
<div class="formrow"><h3>Klucz WPA-PSK HaLow</h3><div class="actions"><input id="hkey" type="password" maxlength="64" placeholder="64 znaki HEX" autocomplete="new-password"><button onclick="applyKey()">Zapisz klucz</button></div><p id="halow-param-result" class="feedback"></p><small>TX-AH 1.x: obie strony muszą mieć zgodny klucz, SSID i parametry radiowe.</small></div>
</div></section>
<section id="networks-tab" class="tab" hidden>
<div class="card"><h2>Wykryj sieci HaLow (STA)</h2><div class="actions"><button id="scan-button" onclick="scanNetworks()">Skanuj</button><button class="secondary" id="scan-results-button" onclick="readScanList()">Pobierz wyniki</button></div><p class="muted">Skanowanie może chwilowo przerwać most.</p><div class="actions"><select id="networks" onchange="chooseNetwork()"><option value="">Wybierz AP</option></select><button class="secondary" onclick="verifySelectedAP()">Sprawdź połączenie z AP</button><button class="secondary" onclick="showTab('radio')">Ustaw SSID</button></div><p id="selected-ap" class="feedback"></p><details><summary>Surowy wynik skanowania</summary><pre id="scan-results">Brak skanowania.</pre></details><small>Wybranie AP nie wymusza połączenia po MAC; znane SSID zostanie skopiowane do konfiguracji.</small></div>
<div class="card"><h2>Szybkie parowanie</h2><p>Ostatnia akcja: <b id="pair-action">---</b> · <b id="pair-event">---</b></p><div class="actions"><button onclick="pairing('pair_start')">Rozpocznij parowanie</button><button class="secondary" onclick="pairing('pair_stop')">Zakończ parowanie</button></div><p id="pair-result" class="feedback"></p><small>Włącz na obu płytkach. Po PAIR SUCCESS zakończ na obu i sprawdź stan.</small></div>
</section>
<section id="esp" class="tab" hidden>
<div class="card"><h2>Wi-Fi ESP32-S3 (2,4 GHz)</h2><p>Status: <b id="home-status">---</b> · IP: <b id="home-ip">---</b></p><p id="home-note" class="feedback"></p><form id="home-form" onsubmit="joinHome(event)"><label>SSID</label><input name="ssid" type="text" maxlength="32" required autocomplete="off"><label>Hasło</label><input name="password" type="password" maxlength="63" autocomplete="off"><div class="actions spaced"><button type="submit">Połącz</button><button class="secondary" type="button" onclick="forgetHome()">Zapomnij sieć</button></div></form></div>
<div class="card"><h2>Kamera OV5640</h2><p>Status: <b id="cam">---</b></p><button onclick="shot()">Odśwież zdjęcie</button><img id="image" alt="Brak zdjęcia"></div>
</section>
<section id="diagnostics" class="tab" hidden>
<div class="card"><h2>Diagnostyka TX-AH i ESP32</h2><p>Surowy odczyt baterii: <b id="bat">---</b> · ADC: <b id="battery-pin-mv">---</b></p>
<div class="formrow"><h3>Kalibracja napięcia akumulatora</h3><p class="muted">Tylko standardowy pojedynczy akumulator Li-ion 18650. Wpisz niezależnie zmierzone napięcie rzeczywiście podłączonego akumulatora. Nie wpisuj napięcia USB ani wartości zgadywanej. Kalibracja jest osobna dla każdej płytki.</p>
<div class="actions"><input id="battery-reference" type="number" step="0.01" min="2.8" max="4.25" placeholder="Napięcie akumulatora w V"><button onclick="calibrateBattery()">Kalibruj</button><button class="secondary" onclick="resetBatteryCalibration()">Usuń kalibrację</button></div><p id="battery-cal-result" class="feedback" aria-live="polite"></p><small>Procent jest szacunkiem z napięcia, nie pomiarem pojemności. Nie wykrywamy automatycznie obecności akumulatora ani ładowania.</small></div><div class="actions"><button onclick="readDiagnostics()">Odczytaj wszystkie parametry</button><button class="secondary" onclick="readPeers()">Odczytaj MAC i stan klientów</button></div><pre id="peers">Brak odczytu.</pre><pre id="diag">Brak odczytu.</pre></div>
</section>
<section id="ota" class="tab" hidden><div class="card"><h2>Aktualizacja ESP32 przez WWW</h2><p>Wybierz plik aplikacji OTA z udanej kompilacji. Nie aktualizuje firmware radiowego TX-AH.</p><form action="/update" method="POST" enctype="multipart/form-data"><input type="file" name="firmware" accept=".bin" required><button type="submit">Aktualizuj ESP32-S3</button></form></div></section>
<script>
function showTab(id){for(const x of document.querySelectorAll('.tab'))x.hidden=x.id!==id;for(const x of document.querySelectorAll('nav button'))x.classList.toggle('active',x.dataset.tab===id);}
function put(id,text){document.getElementById(id).textContent=text;}
function feedback(id,text,kind=''){const e=document.getElementById(id);e.textContent=text;e.className='feedback '+kind;}
async function status(){try{const r=await fetch('/api/status',{cache:'no-store'});if(!r.ok)throw Error('HTTP '+r.status);const x=await r.json();
put('board-id',x.board_id||'---');put('live-status','Online · '+new Date().toLocaleTimeString('pl-PL'));
put('ah',!x.radio?'Brak odpowiedzi':x.connected?'POŁĄCZONY':'Rozłączony');
document.getElementById('ah').style.color=x.connected?'#55da9a':'#ffc479';
put('halow-active',x.halow_mode||'---');put('link-state',x.connected?'CONNECTED':'DISCONNECTED / NIEPOTWIERDZONE');put('pair-action',x.pair_action||'---');put('pair-event',x.pair_event||'---');
const m=(x.rssi||'').match(/-?\d+/);const d=x.connected&&m?Number(m[0]):null;
put('rssi',d===null?'---':d+' dBm');
const bars=d===null?0:d>=-50?5:d>=-65?4:d>=-75?3:d>=-85?2:1;
document.querySelectorAll('#rssi-bars i').forEach((e,i)=>e.classList.toggle('on',i<bars));
const showRate=v=>typeof v==='number'?(v/1000000).toFixed(3)+' Mbit/s':'---';
put('traffic-tx',showRate(x.traffic_tx_bps));put('traffic-rx',showRate(x.traffic_rx_bps));
put('traffic-status',x.traffic_tx_bps!==null||x.traffic_rx_bps!==null?'Aktualny raport TX-AH':x.connected?'Brak świeżego raportu TX-AH':'Łącze niepotwierdzone');
put('cam',x.camera?'GOTOWA':'BRAK');put('bat',x.battery_adc+' ADC');
put('battery-pin-mv',x.battery_adc_mv===null?'---':x.battery_adc_mv+' mV');
const bp=x.battery_percent,bv=x.battery_mv,bar=document.getElementById('battery-bar');
bar.hidden=bp===null;bar.value=bp===null?0:bp;bar.style.accentColor=bp===null?'#71869b':bp<20?'#ff8b79':bp<40?'#ffc479':'#55da9a';
put('battery-level',bp===null?'---':'~ '+bp+'%');put('battery-voltage',bv!==null?(bv/1000).toFixed(2)+' V · szacunek (z podłączonym akumulatorem)':x.battery_calibrated?'Odczyt poza zakresem / brak wiarygodnego pomiaru':'Wymaga kalibracji');
put('home-status',x.wifi_connected?('POŁĄCZONY: '+x.wifi_ssid):(x.wifi_connecting?'ŁĄCZENIE...':'BRAK POŁĄCZENIA'));
put('home-ip',x.wifi_connected?x.wifi_ip:'---');put('home-note',x.wifi_note||'');
}catch(e){put('live-status','Brak odpowiedzi panelu');}}
async function batteryAction(op){
 const v=document.getElementById('battery-reference').value;
 if(op==='set'&&(!v||Number(v)<2.8||Number(v)>4.25)){feedback('battery-cal-result','Wpisz niezależnie zmierzone napięcie 2.8–4.25 V.','warn');return;}
 if(op==='reset'&&!confirm('Usunąć kalibrację baterii na tej płytce?'))return;
 feedback('battery-cal-result','Zapisuję kalibrację…');
 try{const r=await fetch('/api/battery/calibration',{method:'POST',body:new URLSearchParams({op,mv:op==='set'?String(Math.round(Number(v)*1000)):''})});
 const t=await r.text();if(!r.ok)throw Error(t);feedback('battery-cal-result',t,'good');document.getElementById('battery-reference').value='';await status();}
 catch(e){feedback('battery-cal-result','BŁĄD: '+e.message,'bad');}
}
function calibrateBattery(){batteryAction('set');}
function resetBatteryCalibration(){batteryAction('reset');}
async function radioQuery(id){
  const r=await fetch('/api/halow/query?item='+encodeURIComponent(id),{cache:'no-store'});
  const text=await r.text();
  if(!r.ok) throw Error(text);
  return text.trim()||'(pusta odpowiedź)';
}
function radioField(raw,field){
 const m=raw.match(new RegExp('(?:^|\\n)(?:\\s*\\[\\d+\\])?[ \\t]*\\+[ \\t]*'+field+'[ \\t]*:[ \\t]*([^\\r\\n]*)','im'));return m?m[1].trim():null;
}
const currentFields={ssid:'ssid-current',bw:'bw-current',chan:'chan-current'};
const topFields={ssid:'actual-ssid',bw:'actual-bw',chan:'actual-freq'};
const controlFields={ssid:'hssid',bw:'hbw',chan:'hchan'};
function syncFrequency(v){
 const preset=document.getElementById('freq-preset'),input=document.getElementById('hchan');
 input.value=v;const known=['866','868','869','900'].includes(v);preset.value=known?v:v?'custom':'';input.hidden=known||!v;
}
function chooseFrequency(){
 const preset=document.getElementById('freq-preset'),input=document.getElementById('hchan');
 input.hidden=preset.value!=='custom';if(preset.value!=='custom')input.value=preset.value;
 input.dataset.dirty='1';
}
function updateRadioField(id,raw){
 if(!currentFields[id])return null;
 const field={ssid:'SSID',bw:'BSS_BW',chan:'CHAN_LIST'}[id],v=radioField(raw,field);
 if(v===null)throw Error('Brak pola '+field+' w odpowiedzi TX-AH');
 let shown=v||'Brak ustawienia',inputValue=v;
 if(id==='ssid'){shown=v||'Bez SSID';put('ssid-note',v?'':'Pusta nazwa odczytana z TX-AH');}
 if(id==='chan'){inputValue=v.split(',').map(x=>x.trim()).filter(x=>/^\d+$/.test(x)).map(x=>String(Number(x)/10)).join(',');shown=inputValue?inputValue+' MHz':v||'Brak listy';}
 if(id==='bw'){const n=v.match(/^([1248])/);inputValue=n?n[1]:'';}
 put(currentFields[id],shown);put(topFields[id],shown);
 const input=document.getElementById(controlFields[id]);
 if(!input.dataset.dirty&&document.activeElement!==input){if(id==='chan')syncFrequency(inputValue);else input.value=inputValue;}
 return {raw:v,shown,inputValue};
}
async function readSingleSetting(id,manual=false){
 feedback(id+'-result','Odczytywanie TX-AH…');
 try{const raw=await radioQuery(id);const result=updateRadioField(id,raw);
 const input=document.getElementById(controlFields[id]);
 if(manual&&input.dataset.dirty){if(confirm('Wczytać odczytaną wartość i zastąpić niezapisane pole?')){delete input.dataset.dirty;if(id==='chan')syncFrequency(result.inputValue);else input.value=result.inputValue;}}
 feedback(id+'-result','Odczyt OK: '+result.shown+(input.dataset.dirty?' · pole zawiera niezapisane zmiany.':''),'good');return result;
 }catch(e){put(currentFields[id],'Błąd odczytu');put(topFields[id],'Błąd odczytu');if(id==='ssid')put('ssid-note','Brak aktualnego potwierdzenia');feedback(id+'-result','BŁĄD: '+e.message,'bad');return null;}
}
let settingsBusy=false;
async function readRadioSettings(manual=false){
 if(settingsBusy){feedback('settings-status','Odczyt jest już w toku.');return;}
 settingsBusy=true;const b=document.getElementById('read-all-settings');b.disabled=true;feedback('settings-status','Pobieranie SSID, szerokości i częstotliwości…');
 try{let ok=0;for(const id of ['ssid','bw','chan'])if(await readSingleSetting(id,manual))ok++;feedback('settings-status','Zakończono odczyt: '+ok+'/3 parametrów.',ok===3?'good':'warn');}
 finally{settingsBusy=false;b.disabled=false;}
}
async function readPeers(){
 const el=document.getElementById('peers');
 try{const raw=await radioQuery('cfg');const lines=raw.split(/\r?\n/);const peers=lines.filter(x=>/STA\d+\s*:/i.test(x));el.textContent=peers.length?peers.join('\n'):'Brak wpisów STA w odpowiedzi.\n'+raw;const list=peers.map(x=>{const m=x.match(/(?:[a-f0-9]{2}:){5}[a-f0-9]{2}/i);return m?m[0]+(/connect\s*:\s*1\b/i.test(x)?' · połączony':' · niepołączony'):x.trim();});put('peer-summary',list.join(' | ')||'Brak wpisów STA');}
 catch(e){el.textContent='BŁĄD: '+e.message;put('peer-summary','Błąd odczytu klientów');}
}
let scanNetworksFound=[],lastScanLog='',listRequest=0,scanBusy=false;
function parseAssociationSSIDs(raw){
 const names=new Map();
 const re=/send\s+assoc\s+request\s+to\s+((?:[a-f0-9]{2}:){5}[a-f0-9]{2})\s*,\s*ssid=([^\r\n]*?)\s*\(freq:(\d+(?:\.\d+)?)\)/ig;
 for(const m of raw.matchAll(re)){const name=m[2].trim();if(name)names.set(m[1].toLowerCase(),name);}
 return names;
}
function enrichAPNames(aps,log,conn,cfg,ssidRaw){
 const names=parseAssociationSSIDs(log);
 const connected=/^(?:[ \t]*\[\d+\])?[ \t]*\+CONNECTED[ \t]*\r?$/im.test(conn);
 const isSTA=/\brole\s*:\s*sta\b/i.test(cfg);
 const configured=radioField(ssidRaw,'SSID');
 for(const ap of aps){
   if(ap.ssid){ap.nameSource='skan';continue;}
   if(!connected||!isSTA||!verifyPeer(cfg,ap.mac))continue;
   if(names.has(ap.mac)){ap.ssid=names.get(ap.mac);ap.nameSource='log zestawienia połączenia';}
   else if(configured){ap.ssid=configured;ap.nameSource='konfiguracja połączonego STA';}
   ap.connected=true;
 }
 return aps;
}
function parseScanAPs(raw){
 const marker=/BSS\s*List\s*:/i.exec(raw);
 if(!marker)return [];
 // Moduł może dołączyć asynchroniczne statystyki. Nie traktujemy ich jako sieci.
 const block=raw.slice(marker.index+marker[0].length).split(/\bLMAC\s+STATUS\s*:/i)[0];
 const rows=block.split(/\[\d+\](?=\s*,|\s*ssid\s*[:=])/i);
 const found=new Map();
 for(const row of rows){
   const b=row.match(/\bbssid\s*[:=]\s*((?:[a-f0-9]{2}:){5}[a-f0-9]{2})\b/i);
   if(!b)continue;
   const mac=b[1].toLowerCase();
   const name=row.match(/(?:^|[\s,])ssid\s*[:=][ \t]*(?:"([^"]*)"|([^,;\r\n]*))/i);
   const ssid=name?(name[1]??name[2]??'').trim():'';
   const f=row.match(/\bfreq\s*[:=]\s*(\d+(?:\.\d+)?)/i);
   const sig=row.match(/\bsignal\s*[:=]\s*(-?\d+)/i);
   const bw=row.match(/\bbw\s*[:=]\s*(\d+)/i);
   const num=f?Number(f[1]):null;
   const freq=num===null?null:num>=1000?num/10:num;
   found.set(mac,{mac,ssid,freq,rssi:sig?Number(sig[1]):null,bw:bw?Number(bw[1]):null});
 }
 return [...found.values()];
}
function describeAP(ap){
 return (ap.ssid||'(bez SSID)')+(ap.connected?' [połączony]':'')+' · '+ap.mac+(ap.freq!==null?' · '+ap.freq+' MHz':'')+(ap.rssi!==null?' · '+ap.rssi+' dBm':'');
}
async function readScanList(scanWarning=''){
 const request=++listRequest,el=document.getElementById('scan-results'),select=document.getElementById('networks'),button=document.getElementById('scan-results-button');
 const old=select.value;button.disabled=true;feedback('selected-ap','Pobieranie listy i weryfikacja SSID…');
 try{
   const raw=await radioQuery('scanlist');const aps=parseScanAPs(raw);
   let conn='',cfg='',ssid='';
   if(aps.some(ap=>!ap.ssid)){try{conn=await radioQuery('conn');cfg=await radioQuery('cfg');ssid=await radioQuery('ssid');}catch(e){/* Keep verified scan rows even if supplementary reads fail. */}}
   if(request!==listRequest)return;
   scanNetworksFound=enrichAPNames(aps,lastScanLog+'\n'+raw,conn,cfg,ssid);
   el.textContent=(scanWarning?scanWarning+'\n\n':'')+raw;
   const opts=[new Option('Wybierz wykryty AP','')];for(const ap of scanNetworksFound)opts.push(new Option(describeAP(ap),ap.mac));
   select.replaceChildren(...opts);
   if(!scanNetworksFound.length){feedback('selected-ap','Brak rozpoznanych AP. Zobacz surowy wynik.','warn');}
   else if(scanNetworksFound.length===1||scanNetworksFound.some(x=>x.mac===old)){
     select.value=scanNetworksFound.some(x=>x.mac===old)?old:scanNetworksFound[0].mac;chooseNetwork();
   }else feedback('selected-ap','Wykryto '+scanNetworksFound.length+' AP. Wybierz z listy.','good');
 }catch(e){if(request===listRequest){el.textContent=(scanWarning?scanWarning+'\n\n':'')+'BŁĄD: '+e.message;feedback('selected-ap','Nie udało się odświeżyć listy: '+e.message+' (poprzednia lista może być nieaktualna).','bad');}}
 finally{if(request===listRequest)button.disabled=false;}
}
function chooseNetwork(){
 const ap=scanNetworksFound.find(x=>x.mac===document.getElementById('networks').value);
 const detail=document.getElementById('selected-ap');
 if(!ap){detail.textContent='';return;}
 detail.textContent=describeAP(ap)+(ap.nameSource?' · Źródło nazwy: '+ap.nameSource:'')+(ap.bw>0?' · BW raportowane: '+ap.bw:'')+(ap.ssid?' · SSID dostępne w Konfiguracji radia.':' · AP nie zwrócił nazwy; nie ustawiamy MAC jako SSID.');
 if(ap.ssid){const f=document.getElementById('hssid');if(f.value!==ap.ssid){f.value=ap.ssid;f.dataset.dirty='1';}}
}
function verifyPeer(raw,mac){
 const rows=raw.split(/\r?\n/);
 return rows.some(row=>{const m=row.match(/\bSTA\d+\s*:\s*\[\s*((?:[a-f0-9]{2}:){5}[a-f0-9]{2})\s*,([^\]]*)\]/i);return m&&m[1].toLowerCase()===mac&&/\bconnect\s*:\s*1\b/i.test(m[2]);});
}
async function verifySelectedAP(){
 const ap=scanNetworksFound.find(x=>x.mac===document.getElementById('networks').value);
 const el=document.getElementById('selected-ap');
 if(!ap){el.textContent='Najpierw wybierz AP.';return;}
 try{const conn=await radioQuery('conn');const cfg=await radioQuery('cfg');
 const connected=/(?:^|\r?\n)\s*\+CONNECTED\s*(?:\r?\n|$)/i.test(conn);
 el.textContent=describeAP(ap)+' — '+(connected&&verifyPeer(cfg,ap.mac)?'POTWIERDZONE POŁĄCZENIE Z TYM AP':'Brak potwierdzenia połączenia z tym AP. Nie zmieniono konfiguracji.');
 }catch(e){el.textContent='BŁĄD: '+e.message;}
}
async function scanNetworks(){
 if(scanBusy||!confirm('Skanować sieci HaLow? Może chwilowo przerwać działający most.'))return;
 const b=document.getElementById('scan-button'),b2=document.getElementById('scan-results-button'),el=document.getElementById('scan-results');
 scanBusy=true;b.disabled=true;b2.disabled=true;lastScanLog='';el.textContent='Skanowanie TX-AH...';feedback('selected-ap','Skanowanie TX-AH…');
 let warning='';
 try{
   try{lastScanLog=await runHalow('scan');}catch(e){lastScanLog=e.message;warning='Potwierdzenie skanu: '+e.message;}
   await new Promise(r=>setTimeout(r,4500));
   await readScanList(warning);
 }finally{scanBusy=false;b.disabled=false;b2.disabled=false;}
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
 const input=document.getElementById(controlFields[type]),val=input.value.trim(),out=type+'-result';
 if(!val){feedback(out,'Wybierz lub wpisz wartość.','warn');return;}
 if(!confirm('Zmienić ustawienie TX-AH na '+val+'? Może to rozłączyć radio.'))return;
 feedback(out,'Wysyłam zmianę do TX-AH…');
 try{await runHalow(type,val);const raw=await radioQuery(type);const actual=updateRadioField(type,raw);
 const same=type==='chan'?actual.inputValue===val.split(',').map(x=>String(Number(x.trim()))).join(','):actual.inputValue===val;
 if(same){delete input.dataset.dirty;if(type==='chan')syncFrequency(actual.inputValue);else input.value=actual.inputValue;feedback(out,'ZAPIS POTWIERDZONY ODCZYTEM: '+actual.shown,'good');}
 else feedback(out,'NIE POTWIERDZONO wartości '+val+'. Odczyt: '+actual.shown,'warn');
 }catch(e){feedback(out,'BŁĄD: '+e.message,'bad');}
}
async function refreshStatusAndMode(){await status();await readMode();await readRadioSettings();await readPeers();}
function shot(){document.getElementById('image').src='/capture.jpg?t='+Date.now()}
async function readMode(){
 const el=document.getElementById('halow-mode');
 try{
  const r=await fetch('/api/halow/mode',{cache:'no-store'});
  const t=(await r.text()).trim();
  el.textContent=r.ok?(radioField(t,'MODE')||'Nie rozpoznano trybu'):'BŁĄD: '+t;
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
for(const id of ['hssid','hchan','hbw'])document.getElementById(id).addEventListener('input',e=>e.target.dataset.dirty='1');
(async()=>{await status();await readMode();await readRadioSettings();await readPeers();})();setInterval(status,4500);
</script></main></body></html>
)HTML";

bool requireAuth() {
  if (web.authenticate(PANEL_ADMIN_USER, PANEL_ADMIN_PASS)) return true;
  web.requestAuthentication();
  return false;
}

// TX-AH inserts ANSI terminal colours around unsolicited serial messages.
// Remove CSI sequences, but preserve ordinary text including BSS timestamps.
String stripRadioANSI(const String &src) {
  String out;
  out.reserve(src.length());
  for (size_t i=0;i<src.length();++i) {
    unsigned char c=(unsigned char)src[i];
    if(c==27 && i+1<src.length() && src[i+1]=='[') {
      size_t j=i+2;
      while(j<src.length()) {
        unsigned char k=(unsigned char)src[j];
        if(k>=0x40 && k<=0x7e) {++j;break;}
        ++j;
      }
      i=j-1;
    } else if(c==27) {
      // Ignore a lone ESC (possible partial frame); do not eat following text.
      continue;
    } else {
      out+=char(c);
    }
  }
  return out;
}
String radioProtocolLine(String line) {
  line.trim();
  // Some firmware prefixes replies with numeric log timestamps, e.g. [12345]OK.
  while(line.startsWith("[")) {
    int end=line.indexOf(']');
    if(end<=1)break;
    bool digits=true;
    for(int i=1;i<end;i++) if(line[i]<'0'||line[i]>'9') {digits=false;break;}
    if(!digits)break;
    line=line.substring(end+1);
    line.trim();
  }
  return line;
}
bool radioLine(const String &src, const String &token) {
  String clean=stripRadioANSI(src);
  int pos=0;
  while(pos<(int)clean.length()){
    int nl=clean.indexOf('\n',pos);
    if(nl<0) nl=clean.length();
    String line=radioProtocolLine(clean.substring(pos,nl));
    if(line==token)return true;
    pos=nl+1;
  }
  return false;
}
bool radioError(const String &src) {
  String clean=stripRadioANSI(src);
  int pos=0;
  while(pos<(int)clean.length()){
    int nl=clean.indexOf('\n',pos);
    if(nl<0)nl=clean.length();
    String line=radioProtocolLine(clean.substring(pos,nl));
    if(line=="ERROR"||line.startsWith("ERROR ")||line.startsWith("ERROR:"))return true;
    pos=nl+1;
  }
  return false;
}
// Only aggregate TX/RX reports are accepted, not per-peer tx0/rx0 or estimated PHY rate.
bool parseTrafficLine(const String &raw, bool &isTx, long &bps) {
  String line=radioProtocolLine(stripRadioANSI(raw));line.toLowerCase();
  if(line.startsWith("tx :")||line.startsWith("tx:"))isTx=true;
  else if(line.startsWith("rx :")||line.startsWith("rx:"))isTx=false;
  else return false;
  int data=line.indexOf("data=");if(data<0)return false;
  int open=line.indexOf('(',data+5);if(open<0)return false;
  int close=line.indexOf(')',open+1);if(close<0)return false;
  String rate=line.substring(open+1,close);rate.trim();
  float mult=0.0f;int suffix=0;
  if(rate.endsWith("mbps")){mult=1000000.0f;suffix=4;}
  else if(rate.endsWith("kbps")){mult=1000.0f;suffix=4;}
  else if(rate.endsWith("bps")){mult=1.0f;suffix=3;}
  else return false;
  String num=rate.substring(0,rate.length()-suffix);num.trim();
  bool dot=false,digit=false;
  for(size_t i=0;i<num.length();i++){char c=num[i];if(c=='.'&&!dot){dot=true;continue;}if(c<'0'||c>'9')return false;digit=true;}
  if(!digit)return false;
  float converted=num.toFloat()*mult;
  if(!(converted>=0.0f&&converted<=1000000000.0f))return false;
  bps=(long)(converted+0.5f);return true;
}
void observeRadioByte(char c) {
  static String line;static bool overflow=false;
  if(c=='\r'||c=='\n'){
    if(!overflow&&line.length()){
      bool tx=false;long rate=-1;
      if(parseTrafficLine(line,tx,rate)){
        if(tx){trafficTxBps=rate;trafficTxMillis=millis();}
        else{trafficRxBps=rate;trafficRxMillis=millis();}
      }
      if(line.indexOf("PAIR SUCCESS")>=0)halowPairEvent="PAIR SUCCESS";
      if(line.indexOf("PAIR FAIL")>=0)halowPairEvent="PAIR FAIL";
    }
    line="";overflow=false;
  }else if(!overflow){
    if(line.length()<1024)line+=c;else overflow=true;
  }
}
long liveTraffic(long rate,unsigned long observed) {
  return radioConnected&&rate>=0&&millis()-observed<=TRAFFIC_MAX_AGE?rate:-1;
}
String queryRadio(const String &command, unsigned long timeoutMs = 900) {
  // Odpowiedzi TX-AH moga byc rozne dla roznych wersji firmware.
  String pendingText;
  while (radio.available() && pendingText.length() < 256) {
    int v=radio.read();if(v>=0){observeRadioByte(char(v));pendingText+=char(v);}
  }
  if (pendingText.indexOf("PAIR SUCCESS") >= 0) halowPairEvent = "PAIR SUCCESS";
  if (pendingText.indexOf("PAIR FAIL") >= 0) halowPairEvent = "PAIR FAIL";
  radio.print(command);
  radio.print("\r\n");
  String result;
  result.reserve(320);
  const unsigned long start = millis();
  unsigned long lastRx=start;
  while ((millis() - start) < timeoutMs) {
    while (radio.available()) {
      int v = radio.read();
      if(v>=0){observeRadioByte(char(v));lastRx=millis();if(result.length()<8192)result+=char(v);}
    }
    if (millis()-lastRx>=20 && (radioLine(result,"OK") || radioError(result) ||
        (command == "AT+CONN_STATE" && (radioLine(result,"+CONNECTED") || radioLine(result,"+DISCONNECT"))))) break;
    delay(2);
  }
  result=stripRadioANSI(result);
  if (result.indexOf("PAIR SUCCESS") >= 0) halowPairEvent = "PAIR SUCCESS";
  if (result.indexOf("PAIR FAIL") >= 0) halowPairEvent = "PAIR FAIL";
  if (!command.startsWith("AT+PSK=")) latestRadioResponse = result;
  return result;
}

String trimRadioResult(String s) { s.trim();  return s; }

String parseHalowMode(String raw) {
  raw.toUpperCase();
  if (radioLine(raw,"+MODE:APSTA")||radioLine(raw,"+MODE: APSTA"))return "APSTA";
  if (radioLine(raw,"+MODE:STA")||radioLine(raw,"+MODE: STA"))return "STA";
  if (radioLine(raw,"+MODE:AP")||radioLine(raw,"+MODE: AP"))return "AP";
  if (radioLine(raw,"+MODE:GROUP")||radioLine(raw,"+MODE: GROUP"))return "GROUP";
  return "NIEPOTWIERDZONY";
}

void pollMode() {
  String response = queryRadio("AT+MODE?", 1400);
  if (response.isEmpty() || radioError(response)) {
    halowMode = "BRAK ODCZYTU";
    halowModeRaw = response.isEmpty() ? "(brak odpowiedzi)" : response;
    return;
  }
  halowModeRaw = trimRadioResult(response);
  halowMode = parseHalowMode(response);
}

void readBattery() {
  uint32_t raw=0,mv=0;
  for(int i=0;i<8;i++){raw+=analogRead(PIN_BATTERY_ADC);mv+=analogReadMilliVolts(PIN_BATTERY_ADC);}
  batteryAdc=raw/8;batteryAdcMv=mv/8;
}
int batteryVoltageMv() {
  if(batteryScale<=0.0f||batteryAdcMv<100||batteryAdc>=4090)return -1;
  int mv=(int)(batteryAdcMv*batteryScale+0.5f);
  return mv>=2800&&mv<=4250?mv:-1;
}
int batteryEstimate(int mv) {
  if(mv<0)return -1;
  // Approximate open-circuit voltage curve, ordinary 1S Li-ion; under load can deviate.
  const int v[]={3300,3500,3600,3700,3800,3900,4000,4100,4200};
  const int p[]={0,5,12,25,48,67,82,94,100};
  if(mv<=v[0])return 0;
  for(int i=1;i<9;i++)if(mv<=v[i])return p[i-1]+(mv-v[i-1])*(p[i]-p[i-1])/(v[i]-v[i-1]);
  return 100;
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
  readBattery();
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
  tft.setCursor(14,131);tft.print("Battery: ");
  int battMv=batteryVoltageMv();
  if(battMv>=0){tft.print("~");tft.print(batteryEstimate(battMv));tft.print("% ");tft.print(battMv/1000.0f,2);tft.print("V");}
  else tft.print("UNCAL / N/A");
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
  long tx=liveTraffic(trafficTxBps,trafficTxMillis),rx=liveTraffic(trafficRxBps,trafficRxMillis);
  body += ",\"traffic_tx_bps\":";
  body += tx>=0?String(tx):String("null");
  body += ",\"traffic_rx_bps\":";
  body += rx>=0?String(rx):String("null");
  body += ",\"camera\":";
  body += cameraReady ? "true" : "false";
  body += ",\"battery_adc\":";
  body += String(batteryAdc);
  body += ",\"battery_adc_mv\":";
  body += batteryAdcMv?String(batteryAdcMv):String("null");
  body += ",\"battery_calibrated\":";
  body += batteryScale>0.0f?"true":"false";
  int bv=batteryVoltageMv();
  body += ",\"battery_mv\":";
  body += bv>=0?String(bv):String("null");
  body += ",\"battery_percent\":";
  body += bv>=0?String(batteryEstimate(bv)):String("null");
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
  } else if (radioError(response)) {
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
  if (radioError(response) || !radioLine(response,"OK")) {
    web.send(502, "text/plain; charset=utf-8", String("Nie potwierdzono zmiany trybu. Odpowiedz TX-AH: ") + (response.isEmpty() ? String("(brak)") : response));
    return;
  }
  // Samo OK potwierdza przyjecie polecenia, nie stan po restarcie.
  String actual = queryRadio("AT+MODE?", 1400);
  actual.trim();
  if (!actual.isEmpty() && !radioError(actual)) {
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
    if(radioError(mode)||parseHalowMode(mode)!="STA"){web.send(409,"text/plain; charset=utf-8","Skanowanie dostępne tylko w trybie STA.");return;}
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

void handleBatteryCalibration() {
  if(!requireAuth())return;
  String op=web.arg("op");
  if(op=="reset"){
    if(!batteryPrefs.begin("battery",false)){web.send(500,"text/plain; charset=utf-8","Nie można otworzyć pamięci kalibracji.");return;}
    batteryPrefs.remove("scale");batteryPrefs.end();batteryScale=0.0f;
    web.send(200,"text/plain; charset=utf-8","Usunięto kalibrację.");return;
  }
  String v=web.arg("mv");
  if(op!="set"||v.length()!=4){web.send(400,"text/plain; charset=utf-8","Wymagane zmierzone napięcie w mV.");return;}
  for(size_t i=0;i<v.length();i++)if(v[i]<'0'||v[i]>'9'){web.send(400,"text/plain; charset=utf-8","Nieprawidłowe napięcie.");return;}
  int mv=v.toInt();readBattery();
  if(mv<2800||mv>4250||batteryAdcMv<100||batteryAdc>=4090){web.send(400,"text/plain; charset=utf-8","Napięcie referencyjne lub ADC poza wiarygodnym zakresem.");return;}
  float scale=(float)mv/batteryAdcMv;
  if(scale<0.8f||scale>10.0f){web.send(400,"text/plain; charset=utf-8","Niewiarygodny współczynnik kalibracji; sprawdź pomiar i wejście ADC.");return;}
  if(!batteryPrefs.begin("battery",false)){web.send(500,"text/plain; charset=utf-8","Nie można otworzyć pamięci kalibracji.");return;}
  size_t written=batteryPrefs.putFloat("scale",scale);batteryPrefs.end();
  if(written!=sizeof(float)){web.send(500,"text/plain; charset=utf-8","Błąd zapisu kalibracji.");return;}
  batteryScale=scale;
  web.send(200,"text/plain; charset=utf-8","Zapisano kalibrację na tej płytce.");
}
void setupWeb() {
  web.on("/", HTTP_GET, []() {
    if (!requireAuth()) return;
    web.send_P(200, "text/html; charset=utf-8", PAGE);
  });
  web.on("/api/status", HTTP_GET, handleStatus);
  web.on("/api/battery/calibration",HTTP_POST,handleBatteryCalibration);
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
  if(batteryPrefs.begin("battery",true)){batteryScale=batteryPrefs.getFloat("scale",0.0f);batteryPrefs.end();}
  if(!(batteryScale>=0.8f&&batteryScale<=10.0f))batteryScale=0.0f;
  readBattery();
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
  while(radio.available()){int v=radio.read();if(v>=0)observeRadioByte(char(v));}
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
