# T-HaLow All-in-One ESP32-S3 (prototyp integracyjny)

Projekt zrodłowy dla **LILYGO T-HaLow V1.0**, kolorowego ST7789 ZJY-IPS130-V2.0 (7 pinów, bez CS) i kamery DVP OV5640.

**UWAGA: projekt nie jest skompilowany ani przetestowany na fizycznej plytce. Nie zawiera gotowego `.bin`. NIE wgrywaj przed wykonaniem backupu.**

## Co robi

- Uruchamia TFT ST7789 240×240, pokazuje status TX-AH, kamery i surowy odczyt ADC akumulatora.
- Rozmawia z radiem TX-AH przez UART1 (GPIO4/GPIO5) w formacie komend AT; nie zmienia jego konfiguracji przy starcie.
- Obsluguje modul OV5640 przy zalozeniu zgodnego pinoutu DVP i tasmy FPC; podaje zdjecia JPEG przez `/capture.jpg`.
- Uruchamia lokalny panel WWW na **Wi-Fi 2,4 GHz ESP32-S3** pod `http://192.168.4.1`.
- Daje podglad statusow, reczne przelaczenie roli HaLow AP/STA i aktualizacje OTA z `.bin`.
- **Ethernet RJ45** zostaje obslugiwany przez **odrebny firmware TX-AH** (bridge); NIE implementujemy sterownika Ethernet w ESP32-S3. Sprawdz dzialanie mostu na oryginalnym firmware.
- **MicroSD nie jest obslugiwane:** ST7789 bez CS jest podlaczone do GPIO41/40, wspoldzielonych z TF.

## Tabela polaczen ST7789 7-pin

| ZJY-IPS130-V2.0 | T-HaLow |
|---|---|
| GND | GND |
| VCC | 3V3 |
| SCL | GPIO41 (SCK SPI) |
| SDA | GPIO40 (MOSI SPI) |
| RES | GPIO7 |
| DC | GPIO6 |
| BLK | 3V3 (sprawdz modul) |

Piny radiowe UART1: TX-AH RX GPIO4, TX GPIO5, zgodnie z oryginalnym `utilities.h` LILYGO.
Kamera: piny z oryginalnego `examples/TX_AH_Rx00p_STA/utilities.h`, w `include/config.h`.
**Modul OV5640 dedykowany XIAO ESP32S3 Sense nie ma tutaj potwierdzonej mechanicznej ani elektrycznej zgodnosci zlacza FPC. NIE podlaczaj tasmy bez weryfikacji pinow.**

## 1. Backup oryginalnego programu ESP32-S3 (koniecznie)

1. Zainstaluj Python 3 i podlacz T-HaLow przez USB-C z obsluga danych.
2. Sprawdz numer portu w Menedzerze urzadzen, np. COM5.
3. W cmd w katalogu `tools` uruchom `backup_esp32s3_windows.bat COM5`.
4. Zapisz plik `factory_esp32s3_backup_16mb.bin` w bezpiecznym miejscu.
5. Uwaga: backup ESP32-S3 nie jest automatycznie backupem osobnej pamieci firmware radiowego TX-AH.

Alternatywnie: `python -m esptool --chip esp32s3 -p COM5 read-flash 0 0x1000000 factory.bin`.

## 2. Kompilacja i pierwszy upload (USB)

1. Zainstaluj VS Code z rozszerzeniem PlatformIO.
2. Otworz folder `T_HaLow_AllInOne_ESP32S3`.
3. Otworz `include/config.h` i **zmien haslo lokalnej sieci oraz haslo admina**.
4. Upewnij sie, ze masz wlasciwe piny kamery/zlacza; NIE lacz niezweryfikowanej kamery.
5. Kliknij `PlatformIO: Build`. Dopiero gdy kompilacja sie uda, znajdziesz firmware w `.pio/build/t_halow_v1/firmware.bin`.
6. Po backupie kliknij `PlatformIO: Upload`, wybierajac poprawny port COM.
7. Otworz monitor szeregowy 115200. Haslo Wi-Fi i admin sa ustawione w `config.h`.

`platformio.ini` jest konfiguracja startowa przygotowana na Arduino-ESP32/PlatformIO 6.3.0. Bez uruchomienia kompilacji nie moge potwierdzic zgodnosci wszystkich wersji bibliotek. 

## 3. Panel WWW

1. Polacz telefon lub komputer z siecia **THaLow-Panel** (z haslem zapisanym w `config.h`).
2. Wejdz na `http://192.168.4.1`.
3. Zaloguj sie danymi `PANEL_ADMIN_USER/PANEL_ADMIN_PASS`.
4. W panelu masz status HaLow, migawke kamery i aktualizacje firmware.

Panel jest dostepny **przez lokalne Wi-Fi 2,4 GHz ESP32-S3**, a nie automatycznie przez port RJ45 czy pasmo HaLow. Nie wystawiaj interfejsu na internet; lokalny HTTP nie zapewnia TLS.

## 4. Aktualizacje przez WWW

Po pierwszym wgraniu i uruchomieniu programu, na tej samej stronie mozesz przeslac plik `.pio/build/t_halow_v1/firmware.bin` przez formularz OTA. Aktualizacja zmieni aplikacje **ESP32-S3**, nie firmware TX-AH. Musi pasowac do aktualnej tablicy partycji.

**ESP Web Tools** (https://esphome.github.io/esp-web-tools/) jest alternatywnym **flasherem USB w przegladarce**. Wymaga osobno przygotowanego i opublikowanego skompilowanego obrazu firmware/manifestu HTTPS. Ten ZIP nie udaje gotowego instalatora online i nie zawiera nieskompilowanego `.bin`.

## Co nie jest jeszcze sprawdzone

- Kompilacja projektu w konkretnym srodowisku (brak lokalnego toolchainu ESP32 w tym srodowisku).
- Zgodnosc FPC kamery OV5640 dla XIAO z T-HaLow, fizyczne dzialanie kamery.
- Dzialanie panelu przy rzeczywistym trybie TX-AH (zalezy od wersji firmware komend AT).
- Integracja ruchu kamery: zawias PAN/TILT jest **reczny**, to nie napedy sterowane programowo.
- Dzialanie portu RJ45 wymaga poprawnie skonfigurowanego firmware mostu TX-AH.
- Odczyt ADC baterii jest surowy, NIE przelicza sie bez kalibracji na procenty.
- Karta microSD: obecny 7-pinowy TFT bez CS uniemożliwia bezpieczne wspoldzielenie tej samej magistrali SPI z SD.

## Oficjalne odniesienia

- https://github.com/Xinyuan-LilyGO/T-Halow
- https://github.com/Xinyuan-LilyGO/T-Halow/blob/master/examples/TX_AH_Rx00p_STA/utilities.h
- https://wiki.lilygo.cc/products/t-halow-series/t-halow/
- https://esphome.github.io/esp-web-tools/
- https://docs.espressif.com/projects/esptool/en/latest/esp32s3/esptool/basic-commands.html
