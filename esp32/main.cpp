#include <Arduino.h>
#include <BLEDevice.h>
#include <BLEUtils.h>
#include <BLEClient.h>

#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <esp_system.h>

#define FIRMWARE_VERSION "v1.1.0"

static const char* AP_SSID = "esp-bonprinter";
static const char* DEFAULT_PRINTER_MAC = "AA:BB:CC:DD:EE:FF";
static const char* DEFAULT_SERVICE_UUID = "e7810a71-73ae-499d-8c15-faa9aef0c3f2";

static Preferences prefs;
static WebServer server(80);
static String cfgSsid, cfgPass, printerMac, serviceUuid;
static char csrfToken[33];
static String pendingText;
static bool printPending = false;
static bool printFailed = false;
static bool printerAvailable = true;
static uint32_t printJobId = 0;
static const char* printResult = "";
static SemaphoreHandle_t printMutex;
static SemaphoreHandle_t disconnected;
static SemaphoreHandle_t scanCompleted;
static TaskHandle_t printTaskHandle = nullptr;
static BLEClient* printerClient = nullptr;
static bool scanPending = false;
static bool scanFailed = false;
static uint32_t scanJobId = 0;
static String scanResult;

// Optional: falls du eine bestimmte Characteristic-UUID erzwingen willst, hier eintragen:
static BLEUUID PREFERRED_CHAR_UUID("00002af1-0000-1000-8000-00805f9b34fb");

static BLEAdvertisedDevice* targetDevice = nullptr;
static BLERemoteCharacteristic* printerChar = nullptr;
static bool doConnect = false;

class AdvertisedDeviceCallbacks : public BLEAdvertisedDeviceCallbacks {
  // Prüft gefundene BLE-Geräte und merkt den Bondrucker per MAC-Adresse vor.
  void onResult(BLEAdvertisedDevice advertisedDevice) override {
    String addr = advertisedDevice.getAddress().toString().c_str();
    addr.toUpperCase();
    if (addr == printerMac) {
      advertisedDevice.getScan()->stop();
      targetDevice = new BLEAdvertisedDevice(advertisedDevice);
      doConnect = true;
    }
  }
};
static AdvertisedDeviceCallbacks printerScanCallbacks;

class PrinterClientCallbacks : public BLEClientCallbacks {
  void onConnect(BLEClient*) override {}
  void onDisconnect(BLEClient*) override {
    xSemaphoreGive(disconnected);
  }
};

// Sucht in einem BLE-Service die bevorzugte oder alternativ eine andere beschreibbare Characteristic.
BLERemoteCharacteristic* findWritableCharacteristic(BLERemoteService* service) {
  if (!service) return nullptr;

  auto* map = service->getCharacteristics();
  if (!map) return nullptr;

  // 1. Zuerst prüfen, ob eine bekannte Write-Characteristic vorhanden ist
  for (auto& entry : *map) {
    BLERemoteCharacteristic* chr = entry.second;
    if (chr && (chr->canWrite() || chr->canWriteNoResponse())) {
      if (chr->getUUID().equals(PREFERRED_CHAR_UUID)) {
        return chr;
      }
    }
  }

  // 2. Sonst die erste schreibbare Characteristic im Service nehmen
  for (auto& entry : *map) {
    BLERemoteCharacteristic* chr = entry.second;
    if (chr && (chr->canWrite() || chr->canWriteNoResponse())) {
      return chr;
    }
  }
  return nullptr;
}

// Druckt den übergebenen Text als ESC/POS-Paket und teilt ihn für BLE in kleinere Blöcke auf.
bool sendEscPosText(BLERemoteCharacteristic* chr, String text) {
  if (!chr) return false;

  // ESC @ (0x1B, 0x40) initialisiert den Drucker, \n schiebt das Papier vor
  String payload = String((char)0x1B) + String((char)0x40) + text + "\n\n\n";
  bool withResponse = chr->canWrite() && !chr->canWriteNoResponse();
  const size_t chunkSize = 20;
  uint8_t* data = (uint8_t*)payload.c_str();

  for (size_t offset = 0; offset < payload.length(); offset += chunkSize) {
    if (!chr->getRemoteService()->getClient()->isConnected()) return false;
    size_t length = min(chunkSize, payload.length() - offset);
    chr->writeValue(data + offset, length, withResponse);
    delay(20);
  }
  return chr->getRemoteService()->getClient()->isConnected();
}

static const char PAGE[] PROGMEM = R"HTML(<!doctype html>
<html lang="de"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Bonprinter</title>
<style>
*{box-sizing:border-box}
body{margin:0;min-height:100vh;padding:48px 20px;background:#f1f5f4;color:#1c3133;font:16px/1.5 system-ui,-apple-system,sans-serif}
.app{max-width:520px;margin:auto}
.header{display:flex;align-items:center;gap:14px;margin-bottom:26px}
.logo{display:grid;place-items:center;width:52px;height:52px;border-radius:16px;background:#176e64;color:#fff;flex:none}
.logo svg{width:28px;height:28px}
h1,h2,p{margin:0}
h1{font-size:1.55rem;letter-spacing:-.03em;line-height:1.2}
.subtitle,.description,.hint{color:#647a7a}
.subtitle{font-size:.9rem}
.card{background:#fff;border:1px solid #e1eae8;border-radius:20px;box-shadow:0 12px 35px rgba(34,70,65,.08);overflow:hidden}
.tabs{display:flex;padding:8px;gap:4px;background:#e8f0ee}
button{font:inherit;cursor:pointer}
.tabs button{flex:1;padding:11px;border:0;border-radius:12px;background:transparent;color:#607977;font-weight:600}
.tabs button.on{background:#fff;color:#176e64;box-shadow:0 2px 6px rgba(34,70,65,.1)}
.content{padding:28px}
.tab{display:none}.tab.on{display:block}
h2{font-size:1.2rem;letter-spacing:-.02em}
.description{font-size:.9rem;margin:5px 0 24px}
label{display:block;margin-bottom:6px;font-size:.88rem;font-weight:650}
textarea,input{display:block;width:100%;margin:0 0 18px;padding:12px 14px;border:1px solid #ccdcd8;border-radius:10px;background:#fbfdfc;color:#1c3133;font:inherit}
textarea{min-height:170px;resize:vertical}
textarea:focus,input:focus{outline:2px solid #86c7b9;outline-offset:1px;border-color:#176e64}
.hint{font-size:.8rem;margin:-11px 0 18px}
.password-toggle{display:flex;align-items:center;gap:8px;margin:-7px 0 18px;font-weight:400;cursor:pointer}
.password-toggle input{width:16px;height:16px;margin:0;padding:0;accent-color:#176e64}
.primary{width:100%;padding:12px 16px;border:0;border-radius:10px;background:#176e64;color:#fff;font-weight:650}
.primary:hover{background:#10594f}
.secondary{width:100%;margin-top:10px;padding:12px 16px;border:1px solid #ccdcd8;border-radius:10px;background:#fff;color:#176e64;font-weight:650}
.secondary:hover{background:#f1f5f4}
button:focus-visible{outline:2px solid #176e64;outline-offset:2px}
#msg:not(:empty){margin-top:20px;padding:12px 14px;border-radius:10px;background:#e5f5ee;color:#176048;font-size:.9rem}
#msg.error:not(:empty){background:#fcebea;color:#a52d25}
.scan-results{list-style:none;padding:0;margin:20px 0 0}
.scan-results li{padding:12px 0;border-bottom:1px solid #e1eae8;overflow-wrap:anywhere}
.scan-results small{display:block;color:#647a7a}
footer{text-align:center;margin-top:22px;font-size:.85rem;color:#647a7a}
footer a{color:#647a7a}
footer a:hover{color:#176e64}
@media(max-width:480px){body{padding:28px 16px}.content{padding:22px}}
</style></head><body>
<main class="app">
<header class="header">
<div class="logo" aria-hidden="true"><svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round"><path d="M6 9V3h12v6M6 18H4a2 2 0 0 1-2-2v-5a2 2 0 0 1 2-2h16a2 2 0 0 1 2 2v5a2 2 0 0 1-2 2h-2"/><path d="M6 14h12v7H6zM18 12h.01"/></svg></div>
<div><h1>Bonprinter</h1><p class="subtitle">Dein Drucker im Netzwerk</p></div>
</header>
<div class="card">
<nav class="tabs" aria-label="Bereiche">
<button type="button" id="b0" class="on" onclick="show(0)">Print</button><button type="button" id="b1" onclick="show(1)">Config</button><button type="button" id="b2" onclick="show(2)">BT Scanner</button>
</nav>
<div class="content">
<section id="t0" class="tab on"><h2>Text drucken</h2><p class="description">Schreibe eine Nachricht für deinen Bon.</p>
<form onsubmit="return send('/print',this)">
<label for="text">Dein Text</label><textarea id="text" name="text" placeholder="Was möchtest du drucken?" required></textarea><button class="primary">Drucken</button><button type="reset" class="secondary">Text löschen</button></form></section>
<section id="t1" class="tab"><h2>Einstellungen</h2><p class="description">Verbinde den Bonprinter mit deinem Netzwerk und Drucker.</p>
<form onsubmit="return send('/config',this)">
<label for="ssid">WLAN-Name (SSID)</label><input name="ssid" id="ssid" autocomplete="off">
<label for="pass">WLAN-Passwort</label><input name="pass" id="pass" type="password" autocomplete="new-password" aria-describedby="pass-hint">
<p class="hint" id="pass-hint">Leer lassen, um das gespeicherte Passwort beizubehalten.</p>
<label class="password-toggle"><input type="checkbox" onchange="document.getElementById('pass').type=this.checked?'text':'password'">Passwort anzeigen</label>
<label for="mac">MAC-Adresse des Bonprinters</label><input name="mac" id="mac" placeholder="AA:BB:CC:DD:EE:FF" autocapitalize="characters" spellcheck="false">
<label for="serviceUuid">Service-UUID</label><input name="serviceUuid" id="serviceUuid" placeholder="e7810a71-73ae-499d-8c15-faa9aef0c3f2" maxlength="36" autocapitalize="off" spellcheck="false" required>
<p class="hint">16-, 32- oder 128-Bit-Bluetooth-Service-UUID.</p>
<button class="primary">Speichern</button></form></section>
<section id="t2" class="tab"><h2>BT Scanner</h2><p class="description">Suche nach Bluetooth-Low-Energy-Geräten in der Nähe.</p>
<button type="button" id="scan" class="primary" onclick="scanDevices()">Scan</button>
<p id="scan-message" role="status" aria-live="polite"></p><ul id="scan-results" class="scan-results"></ul></section>
<p id="msg" role="status" aria-live="polite"></p>
</div></div>
<footer><p>Version )HTML" FIRMWARE_VERSION R"HTML(</p><a href="https://github.com/voyagersoft/esp-bonprinter/" target="_blank" rel="noopener noreferrer">Bonprinter auf GitHub (öffnet sich in einem neuen Fenster)</a></footer>
</main>
<script>
function show(i){for(let n=0;n<3;n++){document.getElementById('t'+n).className='tab'+(n==i?' on':'');document.getElementById('b'+n).className=n==i?'on':''}}
function message(text,error){const msg=document.getElementById('msg');msg.textContent=text;msg.className=error?'error':''}
async function scanDevices(){
  const button=document.getElementById('scan'), status=document.getElementById('scan-message'), list=document.getElementById('scan-results');
  button.disabled=true;list.replaceChildren();status.textContent='Scan wird gestartet …';
  try{
    const body=new URLSearchParams({csrfToken:await configLoaded});
    const response=await fetch('/scan',{method:'POST',body});
    if(!response.ok){status.textContent=await response.text();return}
    const id=response.headers.get('X-Scan-Job');
    if(!id)throw new Error('Scanstatus fehlt');
    let result;
    do{
      status.textContent='Suche nach Geräten …';
      result=await fetch('/scan-status?id='+encodeURIComponent(id),{cache:'no-store'});
      if(result.status===202)await new Promise(resolve=>setTimeout(resolve,1000));
    }while(result.status===202);
    if(!result.ok){status.textContent=await result.text();return}
    const devices=await result.json();
    status.textContent=devices.length?`${devices.length} Gerät(e) gefunden.`:'Keine Geräte gefunden.';
    for(const device of devices){
      const item=document.createElement('li'), name=document.createElement('strong');
      name.textContent=device.name||'Unbekanntes Gerät';
      item.append(name);
      const addDetail=text=>{const detail=document.createElement('small');detail.textContent=text;item.append(detail)};
      addDetail(`${device.address} · Signalstärke ${device.rssi} dBm`);
      if(device.txPower!==undefined)addDetail(`Sendeleistung: ${device.txPower} dBm`);
      if(device.appearance!==undefined)addDetail(`Geräteklasse (Appearance): ${device.appearance}`);
      if(device.serviceUuids.length)addDetail(`Angekündigte Dienste: ${device.serviceUuids.join(', ')}`);
      if(device.manufacturerData)addDetail(`Herstellerdaten (Hex): ${device.manufacturerData}`);
      for(const data of device.serviceData)addDetail(`Service-Daten (${data.uuid}): ${data.data}`);
      list.append(item);
    }
  }catch(e){status.textContent='Scanstatus nicht verfügbar. Verbindung zum Bonprinter prüfen.'}
  finally{button.disabled=false}
}
async function submitForm(u,f){
  const button=f.querySelector('button[type="submit"],button:not([type])');
  if(u==='/print')button.disabled=true;
  try{
    const body=new URLSearchParams(new FormData(f));
    body.set('csrfToken',await configLoaded);
    const r=await fetch(u,{method:'POST',body});
    const text=await r.text();
    message(text,!r.ok);
    if(u==='/print' && r.ok){
      const id=r.headers.get('X-Print-Job');
      if(!id)throw new Error('Druckstatus nicht verfügbar.');
      let status;
      do{
        const controller=new AbortController();
        const timeout=setTimeout(()=>controller.abort(),120000);
        try{status=await fetch('/print-status?id='+encodeURIComponent(id),{cache:'no-store',signal:controller.signal})}
        finally{clearTimeout(timeout)}
        if(status.status===202)await new Promise(resolve=>setTimeout(resolve,1000));
      }while(status.status===202);
      message(await status.text(),!status.ok);
    }
  }catch(e){message(u==='/print'?'Druckstatus nicht verfügbar. Bitte den Drucker prüfen, bevor erneut gedruckt wird.':'Verbindung zum Bonprinter fehlgeschlagen.',true)}
  finally{if(u==='/print')button.disabled=false}
}
function send(u,f){submitForm(u,f);return false}
const configLoaded=fetch('/config',{cache:'no-store'}).then(r=>{if(!r.ok)throw new Error();return r.json()}).then(c=>{document.getElementById('ssid').value=c.ssid;document.getElementById('mac').value=c.mac;document.getElementById('serviceUuid').value=c.serviceUuid;return c.csrfToken});
configLoaded.catch(()=>message('Einstellungen konnten nicht geladen werden.',true));
</script></body></html>)HTML";

static String jsonEscape(const String& s) {
  String o;
  for (char c : s) {
    if (c == '"' || c == '\\') o += '\\';
    if (c >= 32) o += c;
  }
  return o;
}

static String hexEncode(const std::string& data) {
  const char hex[] = "0123456789ABCDEF";
  String encoded;
  for (unsigned char byte : data) {
    encoded += hex[byte >> 4];
    encoded += hex[byte & 0x0F];
  }
  return encoded;
}

static bool isValidServiceUuid(const String& uuid) {
  const size_t length = uuid.length();
  if (length != 4 && length != 8 && length != 36) return false;
  for (size_t i = 0; i < length; ++i) {
    char c = uuid[i];
    if (length == 36 && (i == 8 || i == 13 || i == 18 || i == 23)) {
      if (c != '-') return false;
    } else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
      return false;
    }
  }
  return true;
}

// Lädt die dauerhaft gespeicherten Einstellungen aus dem Flash.
void loadConfig() {
  prefs.begin("bonprinter", true);
  cfgSsid = prefs.getString("ssid", "");
  cfgPass = prefs.getString("pass", "");
  printerMac = prefs.getString("mac", DEFAULT_PRINTER_MAC);
  serviceUuid = prefs.getString("service_uuid", DEFAULT_SERVICE_UUID);
  prefs.end();
  printerMac.toUpperCase();
}

// Verbindet mit dem konfigurierten WLAN, sonst wird ein eigener Access Point geöffnet.
void startWifi() {
  if (cfgSsid.length() > 0) {
    WiFi.mode(WIFI_STA);
    WiFi.begin(cfgSsid.c_str(), cfgPass.c_str());
    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) delay(200);
    if (WiFi.status() == WL_CONNECTED) {
      Serial.println("WLAN verbunden: " + WiFi.localIP().toString());
      return;
    }
    WiFi.disconnect(true);
  }
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID);
  Serial.println("AP " + String(AP_SSID) + ": " + WiFi.softAPIP().toString());
}

// Registriert die Webseite sowie die Endpunkte zum Drucken und Speichern der Konfiguration.
void setupServer() {
  uint8_t randomBytes[16];
  esp_fill_random(randomBytes, sizeof(randomBytes));
  const char hex[] = "0123456789abcdef";
  for (size_t i = 0; i < sizeof(randomBytes); ++i) {
    csrfToken[2 * i] = hex[randomBytes[i] >> 4];
    csrfToken[2 * i + 1] = hex[randomBytes[i] & 0x0f];
  }
  server.on("/", HTTP_GET, []() { server.send_P(200, "text/html", PAGE); });
  server.on("/config", HTTP_GET, []() {
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json",
                "{\"ssid\":\"" + jsonEscape(cfgSsid) + "\",\"mac\":\"" + jsonEscape(printerMac) +
                "\",\"serviceUuid\":\"" + jsonEscape(serviceUuid) + "\",\"csrfToken\":\"" + csrfToken + "\"}");
  });
  server.on("/config", HTTP_POST, []() {
    if (!server.hasArg("csrfToken") || server.arg("csrfToken") != csrfToken) {
      server.send(403, "text/plain", "Ungültiges CSRF-Token");
      return;
    }
    String mac = server.arg("mac");
    mac.trim();
    mac.toUpperCase();
    bool validMac = mac.length() == 17;
    for (size_t i = 0; validMac && i < mac.length(); ++i) {
      const char c = mac[i];
      validMac = (i % 3 == 2) ? c == ':' :
          ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'));
    }
    if (!validMac) {
      server.send(400, "text/plain", "Ungültige MAC (Format AA:BB:CC:DD:EE:FF)");
      return;
    }
    String uuid = server.arg("serviceUuid");
    uuid.trim();
    if (!isValidServiceUuid(uuid)) {
      server.send(400, "text/plain", "Ungültige Service-UUID (4, 8 oder 36 Zeichen)");
      return;
    }
    String pass = server.arg("pass");
    if (!prefs.begin("bonprinter", false)) {
      server.send(500, "text/plain", "Einstellungen konnten nicht gespeichert werden");
      return;
    }
    if (prefs.putString("service_uuid", uuid) != uuid.length()) {
      prefs.end();
      server.send(500, "text/plain", "Service-UUID konnte nicht gespeichert werden");
      return;
    }
    prefs.putString("ssid", server.arg("ssid"));
    if (pass.length() > 0 || server.arg("ssid").length() == 0) prefs.putString("pass", pass);
    prefs.putString("mac", mac);
    prefs.end();
    server.send(200, "text/plain", "Gespeichert, ESP startet neu...");
    delay(500);
    ESP.restart();
  });
  server.on("/print", HTTP_POST, []() {
    if (!server.hasArg("csrfToken") || server.arg("csrfToken") != csrfToken) {
      server.send(403, "text/plain", "Ungültiges CSRF-Token");
      return;
    }
    if (!printTaskHandle) {
      server.send(503, "text/plain", "Druckdienst nicht verfügbar");
      return;
    }
    xSemaphoreTake(printMutex, portMAX_DELAY);
    if (printPending || scanPending) {
      const char* error = scanPending ? "Bluetooth beschäftigt" : "Drucker beschäftigt";
      xSemaphoreGive(printMutex);
      server.send(503, "text/plain", error);
      return;
    }
    if (!printerAvailable) {
      xSemaphoreGive(printMutex);
      server.send(503, "text/plain", "Druckdienst nicht verfügbar; ESP neu starten");
      return;
    }
    pendingText = server.arg("text");
    printPending = true;
    if (++printJobId == 0) ++printJobId;
    const uint32_t jobId = printJobId;
    xSemaphoreGive(printMutex);
    xTaskNotifyGive(printTaskHandle);
    server.sendHeader("X-Print-Job", String(jobId));
    server.send(200, "text/plain", "Druckauftrag angenommen");
  });
  server.on("/print-status", HTTP_GET, []() {
    server.sendHeader("Cache-Control", "no-store");
    if (!printMutex) {
      server.send(503, "text/plain", "Druckdienst nicht verfügbar");
      return;
    }
    xSemaphoreTake(printMutex, portMAX_DELAY);
    const uint32_t jobId = printJobId;
    const bool pending = printPending;
    const bool failed = printFailed;
    const char* result = printResult;
    xSemaphoreGive(printMutex);
    if (jobId == 0 || server.arg("id") != String(jobId)) {
      server.send(404, "text/plain", "Druckstatus nicht mehr verfügbar");
    } else if (pending) {
      server.send(202, "text/plain", "Druckauftrag wird bearbeitet");
    } else {
      server.send(failed ? 500 : 200, "text/plain", result);
    }
  });
  server.on("/scan", HTTP_POST, []() {
    if (!server.hasArg("csrfToken") || server.arg("csrfToken") != csrfToken) {
      server.send(403, "text/plain", "Ungültiges CSRF-Token");
      return;
    }
    if (!printTaskHandle) {
      server.send(503, "text/plain", "Bluetooth-Dienst nicht verfügbar");
      return;
    }
    xSemaphoreTake(printMutex, portMAX_DELAY);
    if (printPending || scanPending || !printerAvailable) {
      const char* error = printerAvailable ? "Bluetooth beschäftigt" : "Bluetooth-Dienst nicht verfügbar; ESP neu starten";
      xSemaphoreGive(printMutex);
      server.send(503, "text/plain", error);
      return;
    }
    scanPending = true;
    scanResult = "";
    if (++scanJobId == 0) ++scanJobId;
    const uint32_t jobId = scanJobId;
    xSemaphoreGive(printMutex);
    xTaskNotifyGive(printTaskHandle);
    server.sendHeader("X-Scan-Job", String(jobId));
    server.send(200, "text/plain", "Scan gestartet");
  });
  server.on("/scan-status", HTTP_GET, []() {
    server.sendHeader("Cache-Control", "no-store");
    if (!printMutex) {
      server.send(503, "text/plain", "Bluetooth-Dienst nicht verfügbar");
      return;
    }
    xSemaphoreTake(printMutex, portMAX_DELAY);
    const uint32_t jobId = scanJobId;
    const bool pending = scanPending;
    const bool failed = scanFailed;
    const String result = scanResult;
    xSemaphoreGive(printMutex);
    if (jobId == 0 || server.arg("id") != String(jobId)) {
      server.send(404, "text/plain", "Scanstatus nicht mehr verfügbar");
    } else if (pending) {
      server.send(202, "text/plain", "Scan läuft");
    } else {
      server.send(failed ? 500 : 200, failed ? "text/plain" : "application/json", result);
    }
  });
  server.begin();
}

// Sucht den Bondrucker per BLE, verbindet sich und druckt den Text.
void printText(const String& text, bool& failed, const char*& result, bool& available) {
  failed = true;
  targetDevice = nullptr;
  doConnect = false;
  BLEScan* scan = BLEDevice::getScan();
  scan->start(10, false);
  scan->clearResults();
  if (!doConnect || targetDevice == nullptr) {
    result = "Bondrucker nicht gefunden";
    return;
  }
  doConnect = false;
  BLEClient* client = printerClient;
  if (client->connect(targetDevice)) {
    Serial.println("Bondrucker gefunden");
    client->getServices();
    printerChar = findWritableCharacteristic(client->getService(BLEUUID(serviceUuid.c_str())));
    if (printerChar != nullptr) {
      Serial.println("Service-UUID: " + serviceUuid);
      Serial.print("Characteristic-UUID: ");
      Serial.println(printerChar->getUUID().toString().c_str());
      Serial.println("Drucktext:");
      Serial.println(text);
      if (sendEscPosText(printerChar, text)) {
        delay(600);
        if (client->isConnected()) {
          failed = false;
          result = "Druckversuch abgeschlossen.";
        } else {
          result = "Verbindung zum Bondrucker unterbrochen; Druckstatus unbekannt.";
        }
      } else {
        result = "Verbindung zum Bondrucker unterbrochen; Druckstatus unbekannt.";
      }
    } else {
      result = "Keine beschreibbare Characteristic für den Druckdienst gefunden.";
    }
    if (client->isConnected()) client->disconnect();
    // Den Client erst nach bestätigter Trennung erneut verwenden.
    if (xSemaphoreTake(disconnected, pdMS_TO_TICKS(10000)) != pdTRUE) {
      failed = true;
      available = false;
      result = "Bluetooth-Verbindung nicht getrennt; ESP neu starten.";
    }
  } else {
    result = "Verbindung zum Bondrucker fehlgeschlagen.";
  }
  printerChar = nullptr;
  delete targetDevice;
  targetDevice = nullptr;
}

void onScanCompleted(BLEScanResults) {
  xSemaphoreGive(scanCompleted);
}

void runDeviceScan() {
  BLEScan* scan = BLEDevice::getScan();
  scan->setAdvertisedDeviceCallbacks(nullptr);
  String result = "[";
  bool failed = false;
  bool available = true;
  if (!scan->start(10, onScanCompleted, false)) {
    failed = true;
    result = "Bluetooth-Scan konnte nicht gestartet werden.";
  } else if (xSemaphoreTake(scanCompleted, pdMS_TO_TICKS(20000)) != pdTRUE) {
    scan->stop();
    failed = true;
    available = false;
    result = "Bluetooth-Scan nicht abgeschlossen; ESP neu starten.";
  } else {
    BLEScanResults devices = scan->getResults();
    for (int i = 0; i < devices.getCount(); ++i) {
      BLEAdvertisedDevice device = devices.getDevice(i);
      String address = device.getAddress().toString().c_str();
      address.toUpperCase();
      String entry = (i ? ",{\"name\":\"" : "{\"name\":\"") + jsonEscape(String(device.getName().c_str()));
      entry += "\",\"address\":\"" + address + "\",\"rssi\":" + String(device.getRSSI());
      if (device.haveTXPower()) entry += ",\"txPower\":" + String(device.getTXPower());
      if (device.haveAppearance()) entry += ",\"appearance\":" + String(device.getAppearance());
      entry += ",\"serviceUuids\":[";
      for (int j = 0; j < device.getServiceUUIDCount(); ++j) {
        if (j) entry += ",";
        entry += "\"" + jsonEscape(String(device.getServiceUUID(j).toString().c_str())) + "\"";
      }
      entry += "]";
      if (device.haveManufacturerData()) {
        entry += ",\"manufacturerData\":\"" + hexEncode(device.getManufacturerData()) + "\"";
      }
      entry += ",\"serviceData\":[";
      for (int j = 0; j < device.getServiceDataCount(); ++j) {
        if (j) entry += ",";
        entry += "{\"uuid\":\"" + jsonEscape(String(device.getServiceDataUUID(j).toString().c_str()));
        entry += "\",\"data\":\"" + hexEncode(device.getServiceData(j)) + "\"}";
      }
      entry += "]}";
      if (!result.concat(entry)) {
        failed = true;
        result = "Nicht genügend Speicher für Scanergebnisse.";
        break;
      }
    }
    if (!failed && !result.concat("]")) {
      failed = true;
      result = "Nicht genügend Speicher für Scanergebnisse.";
    }
  }
  if (available) {
    scan->clearResults();
    scan->setAdvertisedDeviceCallbacks(&printerScanCallbacks);
  }
  xSemaphoreTake(printMutex, portMAX_DELAY);
  scanResult = result;
  scanFailed = failed;
  printerAvailable = available;
  scanPending = false;
  xSemaphoreGive(printMutex);
}

void printTask(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    xSemaphoreTake(printMutex, portMAX_DELAY);
    const bool scanning = scanPending;
    String text = pendingText;
    xSemaphoreGive(printMutex);
    if (scanning) {
      runDeviceScan();
      continue;
    }
    bool failed;
    bool available = true;
    const char* result;
    printText(text, failed, result, available);
    Serial.println(result);
    xSemaphoreTake(printMutex, portMAX_DELAY);
    printFailed = failed;
    printResult = result;
    printerAvailable = available;
    pendingText = "";
    printPending = false;
    xSemaphoreGive(printMutex);
  }
}

// Initialisiert Konfiguration, WLAN, Webserver und BLE.
void setup() {
  Serial.begin(115200);
  Serial.println("Bonprinter " FIRMWARE_VERSION);
  loadConfig();
  startWifi();

  BLEDevice::init("");
  BLEScan* scan = BLEDevice::getScan();
  scan->setAdvertisedDeviceCallbacks(&printerScanCallbacks);
  scan->setActiveScan(true);
  printMutex = xSemaphoreCreateMutex();
  disconnected = xSemaphoreCreateBinary();
  scanCompleted = xSemaphoreCreateBinary();
  if (printMutex && disconnected && scanCompleted) {
    printerClient = BLEDevice::createClient();
    printerClient->setClientCallbacks(new PrinterClientCallbacks());
    xTaskCreate(printTask, "print", 8192, nullptr, 1, &printTaskHandle);
  }
  setupServer();
}

// Bedient den Webserver.
void loop() {
  server.handleClient();
  delay(5);
}
