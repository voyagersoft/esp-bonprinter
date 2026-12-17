#include <Arduino.h>
#include <BLEDevice.h>
#include <BLEUtils.h>
#include <BLEClient.h>

#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>

static const char* AP_SSID = "esp-bonprinter";
static const char* DEFAULT_PRINTER_MAC = "5A:4A:03:F3:C7:B4";

static Preferences prefs;
static WebServer server(80);
static String cfgSsid, cfgPass, printerMac;
static String pendingText;
static bool printPending = false;

static BLEUUID SERVICE_UUID("e7810a71-73ae-499d-8c15-faa9aef0c3f2");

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
void sendEscPosText(BLERemoteCharacteristic* chr, String text) {
  if (!chr) return;

  // ESC @ (0x1B, 0x40) initialisiert den Drucker, \n schiebt das Papier vor
  String payload = String((char)0x1B) + String((char)0x40) + text + "\n\n\n";
  bool withResponse = chr->canWrite() && !chr->canWriteNoResponse();
  const size_t chunkSize = 20;
  uint8_t* data = (uint8_t*)payload.c_str();

  for (size_t offset = 0; offset < payload.length(); offset += chunkSize) {
    size_t length = min(chunkSize, payload.length() - offset);
    chr->writeValue(data + offset, length, withResponse);
    delay(20);
  }
}

static const char PAGE[] PROGMEM = R"HTML(<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Bonprinter</title>
<style>body{font-family:sans-serif;max-width:480px;margin:1em auto;padding:0 1em}
.tabs button{padding:.6em 1.2em;border:1px solid #888;background:#eee}.tabs button.on{background:#fff;border-bottom-color:#fff}
.tab{display:none}.tab.on{display:block}textarea,input{width:100%;box-sizing:border-box;margin:.3em 0 1em;padding:.5em}
textarea{height:10em}#msg{color:#060}</style></head><body>
<div class="tabs"><button id="b0" class="on" onclick="show(0)">Print</button><button id="b1" onclick="show(1)">Config</button></div>
<div id="t0" class="tab on"><form onsubmit="return send('/print',this)">
<label>Text</label><textarea name="text" required></textarea><button>Drucken</button></form></div>
<div id="t1" class="tab"><form onsubmit="return send('/config',this)">
<label>SSID</label><input name="ssid" id="ssid">
<label>Passwort (leer = unverändert)</label><input name="pass" type="password">
<label>MAC des Bonprinters</label><input name="mac" id="mac"><button>Speichern</button></form></div>
<p id="msg"></p>
<script>
function show(i){for(let n=0;n<2;n++){document.getElementById('t'+n).className='tab'+(n==i?' on':'');document.getElementById('b'+n).className=n==i?'on':''}}
function send(u,f){fetch(u,{method:'POST',body:new URLSearchParams(new FormData(f))}).then(r=>r.text()).then(t=>{document.getElementById('msg').textContent=t});return false}
fetch('/config').then(r=>r.json()).then(c=>{ssid.value=c.ssid;mac.value=c.mac});
</script></body></html>)HTML";

static String jsonEscape(const String& s) {
  String o;
  for (char c : s) {
    if (c == '"' || c == '\\') o += '\\';
    if (c >= 32) o += c;
  }
  return o;
}

// Lädt die dauerhaft gespeicherten Einstellungen aus dem Flash.
void loadConfig() {
  prefs.begin("bonprinter", true);
  cfgSsid = prefs.getString("ssid", "");
  cfgPass = prefs.getString("pass", "");
  printerMac = prefs.getString("mac", DEFAULT_PRINTER_MAC);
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
  server.on("/", HTTP_GET, []() { server.send_P(200, "text/html", PAGE); });
  server.on("/config", HTTP_GET, []() {
    server.send(200, "application/json",
                "{\"ssid\":\"" + jsonEscape(cfgSsid) + "\",\"mac\":\"" + jsonEscape(printerMac) + "\"}");
  });
  server.on("/config", HTTP_POST, []() {
    String mac = server.arg("mac");
    mac.trim();
    mac.toUpperCase();
    if (mac.length() != 17) {
      server.send(400, "text/plain", "Ungültige MAC (Format AA:BB:CC:DD:EE:FF)");
      return;
    }
    String pass = server.arg("pass");
    prefs.begin("bonprinter", false);
    prefs.putString("ssid", server.arg("ssid"));
    if (pass.length() > 0 || server.arg("ssid").length() == 0) prefs.putString("pass", pass);
    prefs.putString("mac", mac);
    prefs.end();
    server.send(200, "text/plain", "Gespeichert, ESP startet neu...");
    delay(500);
    ESP.restart();
  });
  server.on("/print", HTTP_POST, []() {
    if (printPending) {
      server.send(503, "text/plain", "Drucker beschäftigt");
      return;
    }
    pendingText = server.arg("text");
    printPending = true;
    server.send(200, "text/plain", "Druckauftrag angenommen");
  });
  server.begin();
}

// Sucht den Bondrucker per BLE, verbindet sich und druckt den Text.
void printText(const String& text) {
  targetDevice = nullptr;
  doConnect = false;
  BLEScan* scan = BLEDevice::getScan();
  scan->start(10, false);
  scan->clearResults();
  if (!doConnect || targetDevice == nullptr) {
    Serial.println("Bondrucker nicht gefunden");
    return;
  }
  doConnect = false;
  BLEClient* client = BLEDevice::createClient();
  if (client->connect(targetDevice)) {
    printerChar = findWritableCharacteristic(client->getService(SERVICE_UUID));
    if (printerChar != nullptr) {
      sendEscPosText(printerChar, text);
      delay(600);
    }
    client->disconnect();
  }
  delete targetDevice;
  targetDevice = nullptr;
}

// Initialisiert Konfiguration, WLAN, Webserver und BLE.
void setup() {
  Serial.begin(115200);
  loadConfig();
  startWifi();
  setupServer();

  BLEDevice::init("");
  BLEScan* scan = BLEDevice::getScan();
  scan->setAdvertisedDeviceCallbacks(new AdvertisedDeviceCallbacks());
  scan->setActiveScan(true);
}

// Bedient den Webserver und führt anstehende Druckaufträge aus.
void loop() {
  server.handleClient();
  if (printPending) {
    printText(pendingText);
    printPending = false;
  }
  delay(5);
}
