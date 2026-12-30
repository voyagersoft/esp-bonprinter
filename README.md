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

## Firmware per Webinstaller installieren

Der [Webinstaller](https://voyagersoft.github.io/esp-bonprinter/) installiert
die aktuelle Firmware per USB auf einem ESP32-Dev-Modul mit mindestens 4 MB
Flash. Benötigt werden ein USB-Datenkabel und ein Browser mit Web Serial, zum
Beispiel Chrome oder Edge auf einem Computer. Den ESP32 anschließen, auf
**Firmware installieren** klicken und den seriellen Anschluss auswählen.
Gegebenenfalls müssen der USB-Treiber installiert oder beim Verbinden die
BOOT-Taste gedrückt werden.

Der Installer bietet beim Installieren das vollständige Löschen des Flashs an.
Dabei gehen gespeicherte Einstellungen verloren. Beim Wechsel der
Partitionstabelle sind vorhandene SPIFFS-Daten auch ohne vollständiges Löschen
nicht mehr verwendbar. Nach der Installation erfolgt die Einrichtung wie unter
**Konfiguration** beschrieben.

Die Installerseite wird bei Änderungen auf `main` mit der dort gebauten Firmware
über GitHub Actions veröffentlicht. Dafür muss in den Repository-Einstellungen
unter **Pages** als Quelle **GitHub Actions** ausgewählt sein. Die Seite lädt
ESP Web Tools von unpkg; zum Installieren ist eine Internetverbindung nötig.

## Firmware bauen

Das PlatformIO-Umgebungsziel `esp32dev` setzt 4 MB Flash voraus und verwendet
die Partitionstabelle `min_spiffs.csv`. Sie bietet mehr Platz für die Firmware
bei verkleinerter SPIFFS-Partition; die beiden OTA-App-Partitionen und der
NVS-Speicher für die Einstellungen bleiben erhalten. Beim Wechsel der
Partitionstabelle sind vorhandene SPIFFS-Daten nicht mehr verwendbar.

## Konfiguration

Ist kein WLAN-Name gespeichert oder die Verbindung nicht möglich, öffnet der
ESP den ungeschützten Access Point `esp-bonprinter`. Mit diesem WLAN verbinden
und im Browser `http://192.168.4.1` öffnen. Ist der ESP mit einem WLAN
verbunden, ist die Webseite stattdessen über seine dortige IP-Adresse
erreichbar. Diese wird beim Start auf der seriellen Schnittstelle mit
115200 Baud ausgegeben.

Im Tab **Config** lassen sich folgende Einstellungen vornehmen:

- **WLAN-Name (SSID):** Name des WLANs, mit dem sich der ESP verbinden soll.
  Ohne SSID startet der eigene Access Point.
- **WLAN-Passwort:** Ein eingegebenes Passwort ersetzt das gespeicherte
  Passwort. Bleibt das Feld bei eingetragener SSID leer, bleibt das bisherige
  Passwort erhalten – auch wenn die SSID geändert wurde. Sind SSID und
  Passwort leer, wird das gespeicherte Passwort gelöscht. Die Checkbox
  „Passwort anzeigen“ zeigt nur den aktuell eingegebenen Text.
- **MAC-Adresse des Bonprinters:** Bluetooth-Adresse des Druckers im Format
  `AA:BB:CC:DD:EE:FF`.
- **Service-UUID:** Bluetooth-LE-Service des Druckers als 16-, 32- oder
  128-Bit-UUID, zum Beispiel `180F` oder
  `e7810a71-73ae-499d-8c15-faa9aef0c3f2`. Ohne gespeicherten Wert wird
  `e7810a71-73ae-499d-8c15-faa9aef0c3f2` verwendet.

**Speichern** legt die Einstellungen dauerhaft auf dem ESP ab und startet ihn
neu. Danach kann sich die IP-Adresse ändern. Der offene Access Point ist für
Geräte in Reichweite ohne Passwort zugänglich. Ein Sicherheitstoken schützt
die Formulare vor fremden Webseiten, ersetzt aber keine Anmeldung: Geräte mit
Netzwerkzugriff können weiterhin Einstellungen ändern und Druckaufträge senden.

Im Tab **Print** zeigt die Webseite nach Annahme eines Druckauftrags dessen
Ergebnis an, etwa wenn der Bondrucker nicht gefunden wurde. Ein abgeschlossener
Druckversuch bestätigt nicht, dass der Bon tatsächlich gedruckt wurde; der
verwendete Bluetooth-Schreibzugriff liefert keine Druckbestätigung.
Während eines Druckauftrags bleibt die Webseite erreichbar; weitere Aufträge
werden bis zum Abschluss als „Drucker beschäftigt“ abgewiesen.

Im Tab **BT Scanner** sucht **Scan** zehn Sekunden lang mit dem ESP32 nach
Bluetooth-Low-Energy-Geräten in Reichweite. Angezeigt werden Gerätename,
Bluetooth-Adresse und Signalstärke (RSSI) sowie, sofern ausgesendet,
Sendeleistung, Appearance, angekündigte Service-UUIDs und Hersteller- oder
Service-Daten. Binäre Hersteller- und Service-Daten werden zur Anzeige als Hex
kodiert. Geräte ohne Namen erscheinen als „Unbekanntes Gerät“. Klassische
Bluetooth-Geräte werden nicht erfasst, und manche Geräte verwenden wechselnde
Adressen. Während des Scans kann nicht gedruckt werden; während eines
Druckauftrags ist kein Scan möglich.

### MAC-Adresse und Service-UUID mit nRF Connect ermitteln

1. Den Drucker einschalten und in **nRF Connect** nach Bluetooth-LE-Geräten
   suchen. Die erforderlichen Bluetooth- und gegebenenfalls
   Standortberechtigungen erteilen.
2. Den Drucker anhand seines Gerätenamens auswählen. Im Scan-Ergebnis steht
   die Bluetooth-Adresse unter dem Namen (Markierung **1** im Screenshot).
   Diese als MAC-Adresse in **Config** eintragen.
3. Angezeigte Service-UUIDs stehen in den Scan-Details (Markierung **2**).
   Die Liste kann unvollständig sein. Über **Connect** lassen sich die Dienste
   und ihre Characteristics nach dem Verbinden genauer untersuchen.
4. Die UUID des Druckdienstes in **Config** eintragen. Der passende Dienst hat
   üblicherweise eine Characteristic mit **Write** oder **Write Without
   Response**. Eine beschreibbare Characteristic allein garantiert noch nicht,
   dass sie Druckdaten annimmt; Herstellerdokumentation oder ein Drucktest
   helfen bei der Auswahl. Die Verbindung in nRF Connect anschließend trennen.

![nRF Connect: MAC-Adresse und Service-UUID im Scan-Ergebnis](doc/nRF%20Connect_Scan.jpg)

Der Drucker muss Bluetooth Low Energy unterstützen. Je nach Smartphone und
Betriebssystem wird seine MAC-Adresse möglicherweise nicht angezeigt; manche
Geräte verwenden außerdem wechselnde Bluetooth-Adressen.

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