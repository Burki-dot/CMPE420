# Proteus VSM Şema Klasörü (Student 1 — Hardware Lead)

Bu klasörde iki dosya var ve **ikisi aynı klasörde durmalı**:
- `project8_secure_lock.pdsprj`: Proteus 8 proje dosyası (şema + sanal cihazlar).
- `project8_secure_lock.hex`: derlenmiş firmware (18 Aralık, `PROTEUS_WDT_DEMO 1` sürümü, 21864 B). MCU'nun **Program File** alanı bu dosyayı **göreli yol** ile gösterir (`project8_secure_lock.hex`), yani proje başka bir bilgisayarda da açılıp çalışır.

Proje dosyasını yalnızca Student 1 (Ilay) düzenler ve kaydeder.

## Şema (son hali)

1. **MCU:** `ATMEGA328P`, `Clock Frequency = 16MHz`. Pin bağlantıları kök dizindeki [README.md](../README.md) bölüm 2 ve `firmware/project8_secure_lock/config.h` ile birebir aynıdır.
2. **Bloklar:** Şema 6 etiketli bloğa ayrıldı: `MCU + LCD`, `INPUTS: KEYPAD`, `INPUTS: EXIT + RESET`, `I2C BUS (EEPROM)`, `POWER STAGE: RELAY DRIVER + BUZZER`, `COMMS (UART / COMPIM)`. Logic Analyser ve I2C Debugger sayfanın solunda, blokların dışında durur ve devreye net etiketleriyle bağlıdır.
3. **Güç katı:** `RELAY_CMD` (PB4) → R3 1k → Q1 `BC547`. Röle bobini +5 V ile `COIL_LOW` arasında, üzerinde ters paralel `1N4007` (D1) flyback diyotu. Rölenin kontağı D2 `LED-GREEN` + R4 330 Ω yükünü (kapı göstergesi) sürer.
4. **I2C hattı:** `M24C04` (U2), `WC` GND'de. SDA/SCL pull-up'ları R1/R2 4.7k, MCU tarafında. EEPROM tarafındaki `SCL_EE` hattında R6 10k pull-up var.
5. **Hata enjeksiyon anahtarı:** anahtarın adı `I2C_CUT` (`SW-SPST`) ve **SCL** hattı üzerinde (`SCL` ↔ `SCL_EE`), SDA değil. Açıldığında EEPROM'a erişim kesilir, FSM `SAFE_FAULT` durumuna geçer ve LCD `FAULT: I2C/MEM` gösterir; kapatıldığında sistem toparlanır. Simülasyon dışında anahtara tıklamak da durumunu değiştirir, sunumdan önce **kapalı** olduğundan emin olun.
6. **COMPIM:** `Physical Port = CNCA0`, 9600 baud, 8N1. com0com çifti `CNCA0 <-> CNCB0`; Python ajanı **CNCB0** portuna bağlanır (`--port CNCB0`, açılmazsa `--port \\.\CNCB0`). COMPIM'in `RXD` ucu MCU RX (PD0) hattını sürer, `TXD` ucu MCU TX (PD1) hattına bağlıdır.
7. **Virtual Terminal sadece dinler:** RXD ucu yalnızca MCU TX (PD1) hattına bağlı, TXD ucu boş. RX hattını sadece COMPIM sürer (iki sürücü aynı RX hattında çakışmasın diye). `DUMP`, `STATUS` gibi komutlar ajan konsolundan (COMPIM üzerinden) gönderilir.
8. **RESET butonu:** R5 10k pull-up, buton GND'ye (T4 testi için).

## Sanal ölçüm cihazları ve doğrulanan okumalar

- **DC Voltmetre:** röle bobininin üzerinde (+5 V ile `COIL_LOW` arası). Boşta **0.00 V**, EXIT/doğru PIN ile röle çekince **+4.41 V** (aradaki ~0.6 V transistör üzerinde düşer, röle her seferinde çekti).
- **Dijital Osiloskop (DC kuplaj):** A = `RELAY_CMD` (PB4), B = `COIL_LOW`. Röle çekerken A yükselir, B düşer.
- **Logic Analyser:** A0–A3 = `ROW1`–`ROW4`, A4 = `SDA`, A5 = `SCL`, A6 = `MCU_TX`. 0.25–0.5 ms çözünürlükte SDA/SCL ve TX paketleri görünür; tuş takımı satır darbeleri çok kısa olduğundan (mikrosaniye) bu çözünürlükte görünmez, daha ince çözünürlük gerekir.
- **I2C Debugger:** kayıtlı şemada **var**: sayfanın en solunda, `SDA` ve `SCL` net etiketleriyle bağlı (SCL'nin MCU tarafı). 16 Aralık şema görüntüsünde (F1) ve 18 Aralık osiloskop ekran görüntülerinde görünür. 18 Aralık notundaki "kayıtlı şemada yok" ifadesi yanlıştı. Ada 18 Aralık'ta ayrıca geçici bir ikinci debugger ekleyip bir sayfa yazmasını yakaladı, sonra Ctrl+Z ile geri aldı ve **kaydetmedi**. Ayrıntılar `CHANGES.md`'de.

## F3 ekran görüntüsü (flyback diyotu var / yok): kaydetmeden

1. Projeyi aç. Otomatik kaydı geri yüklemeyi sorarsa **Hayır**.
2. ▶ Play. Osiloskop penceresi açılmazsa: Debug → Digital Oscilloscope.
3. Osiloskopta Channel A ve B **DC** konumunda olsun; Horizontal düğmesiyle zaman tabanını, rölenin kapanma anı ekranda görünecek şekilde ayarla.
4. Klavyeden `1234#` gir (ya da EXIT butonuna bas). Röle çeker. ~5 s sonra bırakır. B kanalında (`COIL_LOW`) kapanma anını yakala → **Win+Shift+S** ile "diyotlu" görüntüyü al.
5. ■ Stop. Şemada D1'e (`1N4007`) sağ tıkla → **Delete Object**.
6. ▶ Play, 4. adımı tekrarla. Bu sefer kapanma anında `COIL_LOW` üzerinde büyük bir sivri darbe görünür → "diyotsuz" görüntüyü al.
7. ■ Stop. **Ctrl+Z** ile D1'i geri getir ve şemada yerinde olduğunu gözle kontrol et.
8. Proteus'u kapatırken kaydetmeyi sorarsa **Hayır** (No). Sonra `git status` ile `.pdsprj` dosyasının değişmediğini kontrol et.

> **Not (18 Aralık, Ada):** Proteus bir otomatik kayıt klasörü (`Project Backups/`) oluşturabilir; `.gitignore`'a eklendi, commit edilmez. Proje açılırken otomatik kaydı geri yüklemeyi sorarsa **Hayır** deyin.

> **Not:** Bu README, Student 1 (Hardware & Simulation Architect) için 20 Aralık 2026'da güncellendi: eski kontrol listesindeki hatalar düzeltildi (Virtual Terminal yalnızca TX'i dinler, kesme anahtarı SCL üzerinde, COMPIM `CNCA0`), I2C Debugger satırı düzeltildi ve F3 adımları eklendi.
