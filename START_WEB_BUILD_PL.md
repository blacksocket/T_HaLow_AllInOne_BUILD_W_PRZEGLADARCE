# Jak uzyskać .BIN bez instalowania Arduino lub PlatformIO na komputerze

**Uwaga**: to jest kod PROTOTYPU; nie jest sprawdzony ani uruchomiony na realnej płytce.
Firmware `.bin` nie jest dołączony, dopóki kompilacja w chmurze nie zakończy się sukcesem.

## GitHub Actions (kompilacja online)

1. Załóż repozytorium na GitHub. Prześlij do niego **zawartość tego folderu** (pliki w głównym katalogu, także ukryty `.github/workflows/build.yml`).
2. W zakładce **Actions** wybierz **Build T-HaLow ESP32-S3 firmware (PROTOTYPE)**, a potem **Run workflow**.
3. Jeżeli kompilacja się powiedzie, w dolnej części strony zadania pobierz artefakt **T-HaLow-WEB-FLASH-PROTOTYPE**.
4. W artefakcie otrzymasz:
   - `T_HaLow_FACTORY_FLASH_0x0.bin`: pełny obraz do pierwszego wgrania przez USB w przeglądarce pod adres `0x0`.
   - `T_HaLow_APP_OTA.bin`: aplikacja do późniejszego OTA (tylko gdy partycje pozostają takie same).
   - `ACCESS_CREDENTIALS.txt`: nowo wygenerowane hasła Wi-Fi i panelu (trzymaj prywatnie!).
   - `manifest.json` + `index.html`: pliki opcjonalnego, własnego instalatora ESP Web Tools, który trzeba **opublikować na HTTPS** razem z `.bin`.
5. Otwórz `https://espressif.github.io/esptool-js/` w Chrome/Edge; podłącz ESP32-S3 przez USB.
6. Wybierz `T_HaLow_FACTORY_FLASH_0x0.bin`, wpisz adres **0x0**, wgraj. Nie używaj przycisku Erase Entire Flash, zanim nie utworzysz kopii.

`https://esphome.github.io/esp-web-tools/` to strona objaśniająca narzędzia; dla własnego instalatora potrzebny jest manifest na serwerze HTTPS, np. GitHub Pages. Pliki dla instalatora generują się automatycznie po kompilacji.

## Ostrzeżenia dotyczące prototypu

- Instalacja nadpisuje fabryczny program ESP32-S3 i może zmienić jego funkcje. Zrób pełną kopię 16 MB programatorem przed próbą.
- Program **nie** nadpisuje osobnej pamięci TX-AH, o ile nie uruchomisz osobnej procedury flashowania TX-AH.
- Obsługa HaLow/Ethernet zależy od wersji i konfiguracji TX-AH; program wykonuje tylko część funkcji.
- Nie podłączaj kamery OV5640 dla XIAO bez sprawdzenia pinoutu taśmy i zgodności z wejściem FPC T-HaLow.
- Linia GPIO40/41 wyświetlacza ST7789 jest współdzielona z microSD; karta SD jest wyłączona.
- Hasła Wi-Fi i panelu są generowane losowo za każdym razem. Trzymaj `ACCESS_CREDENTIALS.txt` prywatnie.
- Konfiguracja pamięci dostosowana do oficjalnego `boards/T-Halow.json` (qio_qspi), ale nie została zweryfikowana testem fizycznym.
- Nie gwarantuję, że kompilacja przejdzie na pierwszym uruchomieniu. W przypadku błędu potrzebna jest korekta kodu lub wersji bibliotek.
