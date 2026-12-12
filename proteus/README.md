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
