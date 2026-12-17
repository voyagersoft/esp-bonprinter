# ESP32 Bonprinter

## Projektidee

Dieses Projekt soll einen Bondrucker mit einem ESP32 verbinden und das Drucken
von Texten über eine lokale Webseite oder über das Internet ermöglichen.

- Der ESP32 stellt ein eigenes WLAN und darin eine Webseite bereit. Auf dieser
  Seite kann Text eingegeben und direkt auf dem Bondrucker gedruckt werden.
- Zusätzlich fragt der ESP32 regelmäßig eine passwortgeschützte Webseite ab,
  um dort bereitgestellte Texte abzuholen und zu drucken.
- Ein kleines WordPress-Plugin soll die Texteingabe im Internet bereitstellen
  und die Druckaufträge verwalten.

Für den Abruf über das Internet benötigt der ESP32 zusätzlich eine passende
Internetverbindung.

## Firmware bauen

Das PlatformIO-Umgebungsziel `esp32dev` setzt 4 MB Flash voraus und verwendet
die Partitionstabelle `min_spiffs.csv`. Sie bietet mehr Platz für die Firmware
bei verkleinerter SPIFFS-Partition; die beiden OTA-App-Partitionen und der
NVS-Speicher für die Einstellungen bleiben erhalten. Beim Wechsel der
Partitionstabelle sind vorhandene SPIFFS-Daten nicht mehr verwendbar.

## Hardware

- **Portable Thermodrucker**
  - SHUAIGUO Mini Bondrucker Thermo-Belegdrucker - PT-210
    - https://www.amazon.de/dp/B0D9NB8N97
    - Papierformat: 57 mm
    - Bluetooth
    - 1500 mAh Akku
    - 203 dpi
    - Arduino
      - https://github.com/bitbank2/Thermal_Printer
      - https://forum.arduino.cc/t/portable-printer-pt-210/952646
    - 32 EUR
  - NETUM Kabelloser Bluetooth-Belegungs-Thermodrucker - NT-1809DD
    - https://www.amazon.de/dp/B0854CCF75
    - Papiermaße: 58,0 ± 0,1 mm x Durchmesser 40,0 mm
    - Bluetooth-Belegungsdrucker
    - 203 dpi
    - eingebauter wiederaufladbarem 2000 mAh Lithium-Ionen-Akku
    - ESC/POS/STAR kompatibler Befehlsset
    - 46 EUR
- **Netzbetriebene Thermodrucker**
  - Sunydog Thermodrucker 80mm - POS 8370
    - https://www.amazon.de/dp/B0CNYZQ6WJ
    - Papierbreite: 79,5 ± 0,5 mm
    - LAN + USB
    - ESC/POS kompatibeler Belegdrucker
    - 52 EUR
  - ZiStarlilife Kompakter Bondrucker - 8X0K040CFAJ4H3K8AU9HX340W7
    - https://www.amazon.de/dp/B0HTCSTSS5
    - USB-, Serial- und Ethernet-Schnittstelle
    - Unterstützt ESC/POS-Befehle
    - 45 EUR
- **Einbau Thermodrucker**
  - Jeffergarden 58mm Thermo-Belegdrucker - Jeffergardentxaisfkbd0
    - https://www.amazon.de/dp/B0GBPF1F66
    - Druckbreite: Ca.58 mm
    - Der integrierte Thermodrucker verfügt über mehrere Schnittstellen: RS232, TTL, USB, BT
    - 35 EUR
  - PNP-500
    - https://www.instructables.com/How-to-Use-a-Thermal-Printer-With-ESP32-PNP-500-Tu/
  - CSN-A2
  - QR204
    - https://blog.arduino.cc/2023/05/20/control-a-thermal-printer-with-your-arduino/
    - https://hackaday.io/project/206087-printing-bitmap-images-on-a-qr204-thermal-printer
  - EM5820


## Projekte

- Verbinden eines ESP32-S2 mit einem USB Bondrucker
  - https://github.com/touchgadget/esp32-usb-host-demos
  - ESP32-S3: https://www.amazon.de/dp/B0FYFF8CB2/
- Termal Bridge: Give a USB printer a Wi-Fi connection with an ESP32-S3.
  - https://github.com/NitsuaFox/thermal-bridge
- ESP32 Thermal Print Bridge
  - https://github.com/WiFiLabel/esp32-thermal-print-bridge
- Thermal Printer library for arduino/esp32 (serial!)
  - https://github.com/BinaryWorlds/ThermalPrinter