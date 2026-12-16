#include <Arduino.h>
#include <BLEDevice.h>
#include <BLEUtils.h>
#include <BLEClient.h>

static const char* PRINTER_MAC = "5A:4A:03:F3:C7:B4";
static BLEUUID SERVICE_UUID("e7810a71-73ae-499d-8c15-faa9aef0c3f2");

// Optional: falls du eine bestimmte Characteristic-UUID erzwingen willst, hier eintragen:
static BLEUUID PREFERRED_CHAR_UUID("00002af1-0000-1000-8000-00805f9b34fb");

static BLEAdvertisedDevice* targetDevice = nullptr;
static BLERemoteCharacteristic* printerChar = nullptr;
static bool doConnect = false;
static bool printed = false;

class AdvertisedDeviceCallbacks : public BLEAdvertisedDeviceCallbacks {
  void onResult(BLEAdvertisedDevice advertisedDevice) override {
    String addr = advertisedDevice.getAddress().toString().c_str();
    addr.toUpperCase();
    if (addr == PRINTER_MAC) {
      advertisedDevice.getScan()->stop();
      targetDevice = new BLEAdvertisedDevice(advertisedDevice);
      doConnect = true;
    }
  }
};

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

void sendEscPosHello(BLERemoteCharacteristic* chr, String text) {
  if (!chr) return;

  // ESC @ (0x1B, 0x40) initialisiert den Drucker, \n schiebt das Papier vor
  String payload = String((char)0x1B) + String((char)0x40) + text + "\n\n\n";
  bool withResponse = chr->canWrite() && !chr->canWriteNoResponse();
  chr->writeValue((uint8_t*)payload.c_str(), payload.length(), withResponse);
}

void setup() {
  Serial.begin(115200);
  BLEDevice::init("");

  BLEScan* scan = BLEDevice::getScan();
  scan->setAdvertisedDeviceCallbacks(new AdvertisedDeviceCallbacks());
  scan->setActiveScan(true);
  scan->start(10, false);
}

void loop() {
  if (doConnect && targetDevice != nullptr) {
    doConnect = false;

    BLEClient* client = BLEDevice::createClient();
    if (client->connect(targetDevice)) {
      BLERemoteService* service = client->getService(SERVICE_UUID);
      printerChar = findWritableCharacteristic(service);

      if (printerChar != nullptr && !printed) {
        sendEscPosHello(printerChar, "Hallo Daniel: es geht...");
        printed = true;
        delay(600);
      }
      client->disconnect();
    }
  }
  delay(100);
}