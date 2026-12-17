# Proteus VSM Şema Klasörü (Student 1 — Hardware Lead)

Bu klasöre Proteus proje dosyasını (`project8_secure_lock.pdsprj`) kaydet.

## Kontrol Listesi (25 Puanlık Rubrik İçin)
1. **MCU Ayarı:** `ATMEGA328P` → `Clock Frequency = 16MHz`, `CKSEL Fuses = Ext. Crystal`.
2. **Pin Eşleşmesi:** Kök dizindeki [README.md](../README.md) ve `firmware/project8_secure_lock/config.h` tablosuyla birebir aynı olmalıdır.
3. **Bonus Köprüsü (`COMPIM`):**
   - `COMPIM` bileşenini `9600 baud, 8N1` olarak ayarla (`COM1`, karşılığında Windows `com0com` üzerinde `COM1 <-> COM2`).
   - `VIRTUAL TERMINAL` aracını TX/RX hatlarına **paralel (sniffer)** bağla ki canlı demoda hem Python haberleşsin hem de Proteus içinde akan JSON paketleri görünsün.
4. **Sanal Ölçüm Cihazları (Zorunlu):**
   - I2C (`SDA`/`SCL`) hattına **Logic Analyzer / Oscilloscope** bağla.
   - Kapı rölesi bobini / çıkışına **DC Voltmeter** ve ters paralel koruma diyotu (flyback diode, ör. `1N4007`) ekle.
5. **Canlı Hata Enjeksiyonu (Fault Injection):**
   - I2C `SDA` hattına bir **SPST Switch** koy; sunum sırasında anahtarı açtığımızda FSM otomatik olarak `SAFE_FAULT` durumuna geçip kapıyı kilitleyecek, anahtarı kapattığımızda sistemi kurtaracak.

---

## Güncel Durum (16 Aralık) — Proteus şeması tamamlandı

Bu klasörde artık şunlar var:
- `project8_secure_lock.pdsprj` — Proteus 8 proje dosyası (şema + sanal cihazlar).
- `project8_secure_lock.hex` — derlenmiş firmware. MCU'nun **Program File** alanı bu dosyayı **göreli yol** ile gösterir (`project8_secure_lock.hex`), yani proje başka bir bilgisayarda da açılıp çalışır; iki dosya aynı klasörde durmalı.

Yukarıdaki kontrol listesinden farklı olan noktalar:
1. **Virtual Terminal sadece dinler:** RXD ucu yalnızca MCU TX (PD1) hattına bağlı, TXD ucu boş. RX hattını sadece COMPIM sürer (iki sürücü aynı RX hattında çakışmasın diye). `DUMP` gibi komutlar PC tarafından (Python / COMPIM) gönderilir.
2. **COMPIM portu:** `Physical Port = CNCA0`, 9600 baud, 8N1. com0com çifti `CNCA0 <-> CNCB0`; Python ajanı **CNCB0** portuna bağlanır.
3. **Hata enjeksiyon anahtarı:** anahtarın adı `I2C_CUT` ve **SCL** hattı üzerinde (SDA değil). Açıldığında EEPROM'a erişim kesilir, FSM `SAFE_FAULT` durumuna geçer ve LCD `FAULT: I2C/MEM` gösterir; kapatıldığında sistem toparlanır. Simülasyon dışında anahtara tıklamak da durumunu değiştirir, sunumdan önce **kapalı** olduğundan emin olun.

Sanal ölçüm cihazları ve doğrulanan okumalar:
- **DC Voltmetre:** röle bobininin üzerinde (+5 V ile `COIL_LOW` arası). Boşta **0.00 V**, EXIT/doğru PIN ile röle çekince **+4.41 V** (aradaki ~0.6 V transistör üzerinde düşer, röle her seferinde çekti).
- **Dijital Osiloskop (DC kuplaj):** A = `RELAY_CMD` (PB4), B = `COIL_LOW`. Röle çekerken A yükselir, B düşer.
- **Logic Analyser:** A0–A3 = `ROW1`–`ROW4`, A4 = `SDA`, A5 = `SCL`, A6 = `MCU_TX`. 0.25–0.5 ms çözünürlükte SDA/SCL ve TX paketleri görünür; tuş takımı satır darbeleri çok kısa olduğundan (mikrosaniye) bu çözünürlükte görünmez, daha ince çözünürlük gerekir.
- **I2C Debugger:** kayıtlı şemada **yok** (Ada, 18 Aralık: önceki satır yanlıştı). 18 Aralık'ta geçici olarak eklendi (SDA → R1 tarafı, SCL → `I2C_CUT`'ın MCU tarafı), bir sayfa yazması yakalandı, sonra Ctrl+Z ile geri alındı ve **kaydedilmedi**. Gerekirse aynı şekilde Virtual Instruments modundan eklenebilir. Ayrıntılar `CHANGES.md`'de.

Şema 6 etiketli bloğa ayrıldı: `MCU + LCD`, `INPUTS: KEYPAD`, `INPUTS: EXIT + RESET`, `I2C BUS (EEPROM)`, `POWER STAGE: RELAY DRIVER + BUZZER`, `COMMS (UART / COMPIM)`.

> **Not (18 Aralık, Ada):** Proteus bir otomatik kayıt klasörü (`Project Backups/`) oluşturabilir; `.gitignore`'a eklendi, commit edilmez. Proje açılırken otomatik kaydı geri yüklemeyi sorarsa **Hayır** deyin.

> **Not:** Bu README, Student 1 (Hardware & Simulation Architect) tarafından 16 Aralık 2026'da güncellendi.
