# CMPE 420 / CMSE 423 — Project 8: Secure Keypad Access Lock & Context-Aware Sentry

ATmega328P (Proteus VSM) tabanlı, **üstel kaba kuvvet kilitlemeli (exponential lockout)**, **20 kayıtlık EEPROM denetim kayıtçılı (circular ring buffer)** ve **+10% Bonus: Tuş Ritmi Biyometrisi + Dinamik OTP (Hardware-in-the-Loop AI Agent)** destekli güvenli erişim kontrol sistemi.

---

## 1. Depo Klasör Yapısı ve Ekip Görev Dağılımı

Çakışma (merge conflict) yaşamamak için her ekip üyesi kendi modül/klasöründe çalışır:

```text
cmpe420-project8-secure-lock/
├── firmware/
│   └── project8_secure_lock/      # Arduino IDE Projesi (ATmega328P Firmware)
│       ├── project8_secure_lock.ino  [S2] Non-blocking zamanlayıcı süper döngü + WDT
│       ├── config.h                  [Ortak] Pin haritası ve zamanlama sabitleri
│       ├── interfaces.h              [Ortak] S2 <-> S3 <-> S4 fonksiyon sözleşmesi
│       ├── fsm.h / fsm.cpp           [S2] 11 durumlu Timed Extended FSM motoru
│       ├── security_hash.h / .cpp    [S2] Salted SHA-256 & sabit zamanlı kontrol
│       └── drivers_mock.cpp          [S2/S3] Referans sürücüler (S3 drivers_hw.cpp ekleyecek)
├── proteus/                       # [Student 1] Proteus VSM (.pdsprj) devre şeması
├── ai_agent/                      # [Student 4] Host PC Python AI Sentry (COMPIM köprüsü)
├── docs/                          # [Ortak] Formal FSM diyagramı, denklemler, rapor & LLM logbook
└── tools/pc_fsm_tester/           # [S2] Proteus olmadan Windows konsolunda canlı FSM testi
```

| Rol | İsim | Sorumluluk | Bonus (+10) Payı | Çalışacağı Dosyalar |
|---|---|---|---|---|
| **Student 1 (Hardware Lead)** | **Ilay** | Proteus VSM şeması (aşağıdaki pin tablosuna göre, 4x3 keypad + `D2` acil çıkış butonu dahil), röle sürücü + flyback diyot, I2C hattı, `VIRTUAL TERMINAL`, Osiloskop / Logic Analyzer / Voltmetre / I2C Debugger, hata enjeksiyon anahtarları (fault switch), ekran görüntüleri | `COMPIM` + sanal COM portu (com0com) bağlantısı | `proteus/` |
| **Student 2 (Algorithm & FSM Lead)** | **Burak** | Durum diyagramı, non-blocking süper döngü, 10 durumlu Timed Extended FSM, $\Delta t$ tuş ritmi ölçümü, salted PIN hash + üstel kilitleme, matematiksel modelleme | Risk skorlama + adaptasyon modeli (`sentry_model.py`, Ata ile) | `firmware/.../fsm.*`, `security_hash.*`, `project8_secure_lock.ino`, `docs/fsm_and_math_model.md` |
| **Student 3 (Interface Lead)** | **Ada** | 4x4 Keypad, 16x2 LCD ekranları, I2C `24C04` EEPROM (20 kayıtlık ring buffer + bus timeout), Röle/Buzzer, UART `DUMP` komutu ve JSON sürücüleri | Bağlantının firmware tarafı (AUTH/olay JSON çıkışı, ajan komutlarının ayrıştırılması), OTP giriş ekranı | `firmware/.../drivers_hw.cpp` (`config.h` içinde `USE_MOCK_DRIVERS 0` yapılarak aktif edilir) |
| **Student 4 (QA, Safety & AI Lead)** | **Ata** | Tehdit modeli, güvenlik değişmezleri, Watchdog, Fault Injection testleri, LLM Logbook ve Teknik Rapor | Ana Python ajanı `sentry_agent.py` (biyometrik skor + OTP üretimi, CSV log, çevrimdışı durum) | `ai_agent/sentry_agent.py`, `docs/` |

---

## 2. Sabitlenmiş ATmega328P Pin Haritası (`config.h`)

**Student 1** Proteus şemasını ve **Student 3** sürücü kodlarını aşağıdaki pin tablosuna göre kurmalıdır:

| Bileşen | Sinyal | Arduino Uno Pini | ATmega328P Fiziksel Portu | Not |
|---|---|---|---|---|
| **UART (`COMPIM` + Terminal)** | RX / TX | `D0` / `D1` | `PD0 (RXD)` / `PD1 (TXD)` | `9600 baud, 8N1` |
| **Acil Çıkış Butonu** | `INT0` | `D2` | `PD2 (INT0)` | Butonun diğer ucu `GND`; dahili pull-up, düşen kenar kesmesi |
| **I2C EEPROM (`24C04`)** | SDA / SCL | `A4` / `A5` | `PC4 (SDA)` / `PC5 (SCL)` | `4.7k` pull-up + hata testi anahtarı |
| **4x3 Keypad (`KEYPAD-PHONE`)** | Satırlar `R0..R3` | `D4, D5, D6, D7` | `PD4 .. PD7` | Tarama çıkışları (boşta Hi-Z) |
| **4x3 Keypad (`KEYPAD-PHONE`)** | Sütunlar `C0..C2` | `D8, D9, D10` | `PB0 .. PB2` | `INPUT_PULLUP` aktif (A–D sütunu kullanılmıyor) |
| **16x2 LCD (`LM016L`)** | `RS`, `EN` | `D11`, `D3` | `PB3`, `PD3` | `RW` toprağa (`GND`) bağlı |
| **16x2 LCD (`LM016L`)** | `D4 .. D7` | `A0, A1, A2, A3` | `PC0 .. PC3` | 4-bit paralel mod |
| **Kapı Kilit Rölesi** | Kontrol | `D12` | `PB4` | `HIGH` = Kapı Açık (Transistör + Ters Diyot) |
| **Piezo Buzzer** | Kontrol | `D13` | `PB5` | `HIGH` = Aktif (Non-blocking darbe) |

> **Önemli Proteus Ayarı:** `ATMEGA328P` bileşenine çift tıklayıp **Clock Frequency = `16MHz`** yapmayı unutmayın (varsayılan `1MHz` kalırsa `9600 baud` UART bozulur ve zamanlamalar 16 kat yavaşlar).

---

## 3. UART / COMPIM Haberleşme Protokolü (AVR ↔ Python AI Agent)

Varsayılan fabrika PIN'i: **`1234`** (`4–6` hane desteklenir, `#` onaylar, `*` sıfırlar).

### AVR'den Bilgisayara Giden Paketler (TX)
1. **Kalp Atışı (her 1 saniyede):**
   ```json
   {"type":"HB","st":"IDLE","tier":0}
   ```
2. **Yerel PIN Doğrulandığında (yalnızca ajan çevrimiçiyse, Biyometrik Onay İsteği):**
   ```json
   {"type":"AUTH_REQ","len":4,"fails":0,"tier":0,"dt":[185,210,192]}
   ```
   *(`dt`: ardışık tuş basımları arasındaki milisaniye cinsinden uçuş süreleri dizisi; rakamlar asla gönderilmez)*
3. **Durum / Güvenlik Olay Bildirimi:**
   ```json
   {"type":"EVENT","evt":"LOCKOUT_SEC","val":30}
   ```

### Bilgisayardan (Python Ajanı veya Terminal) AVR'ye Gelen Komutlar (RX)
**Ajan isteğe bağlıdır (bonus).** PIN her zaman firmware tarafından doğrulanır; ajan kapıyı tek başına **açamaz**, yalnızca erişimi zorlaştırabilir:
- Ajan son **3 saniyede** hiç satır göndermediyse **çevrimdışı** sayılır ve doğru PIN kapıyı doğrudan açar (`AGENT_OFFLINE` loglanır).
- Ajan çevrimiçiyse doğru PIN'den sonra **1.5 saniye** itiraz (OTP / LOCKOUT) bekler; yanıt gelmezse PIN tek başına kapıyı açar.

- **Kalp Atışı Yanıtı — Ajan Hayatta (karar değildir):**
  ```json
  {"cmd":"ACK"}
  ```
- **Normal Ritim — İtiraz Yok (beklemeden aç):**
  ```json
  {"cmd":"ALLOW"}
  ```
- **Şüpheli Ritim — Dinamik 4 Haneli OTP İste:**
  ```json
  {"cmd":"OTP","code":"4829"}
  ```
- **Saldırı Tespiti — Zorunlu Kilitleme** (süre = `max(formül, sec)`, en fazla 900 s; ajan kilidi kısaltamaz):
  ```json
  {"cmd":"LOCKOUT","sec":60}
  ```
- **20 Kayıtlık EEPROM Denetim Geçmişini Dök (Herhangi bir anda gönderilebilir):**
  ```text
  DUMP
  ```

---

## 4. Derleme ve Hızlı Test

### A) Arduino IDE ile `.hex` Üretme (Proteus İçin)
1. Arduino IDE ile `firmware/project8_secure_lock/project8_secure_lock.ino` dosyasını açın.
2. **Tools → Board → Arduino Uno** seçin.
3. **Sketch → Export Compiled Binary** tıklayın; oluşan `.hex` dosyasını Proteus'taki `ATMEGA328P`'ye gösterin.

### B) Proteus Olmadan Windows Konsolunda Canlı FSM Testi (`g++`)
```powershell
g++ -std=c++14 -Wall -Wextra -Ifirmware/project8_secure_lock tools/pc_fsm_tester/pc_fsm_sim.cpp firmware/project8_secure_lock/fsm.cpp firmware/project8_secure_lock/security_hash.cpp -o tools/pc_fsm_tester/pc_fsm_sim.exe
.\tools\pc_fsm_tester\pc_fsm_sim.exe
.\tools\pc_fsm_tester\pc_fsm_sim.exe --selftest   # Otomatik regresyon testleri (0 = hepsi geçti)
```

### C) Student 3 Gerçek Sürücü Testleri (`drivers_hw.cpp`, Proteus olmadan)
`tools/pc_driver_tester/fakes/` içindeki sahte Arduino / Wire / EEPROM / LCD başlıkları, gerçek sürücü kodunu PC'de simüle edilmiş bir `24C04`, 4x3 keypad ve UART ile çalıştırır:
```powershell
g++ -std=c++14 -Wall -Wextra -DUSE_MOCK_DRIVERS=0 -Itools/pc_driver_tester/fakes -Ifirmware/project8_secure_lock tools/pc_driver_tester/driver_test.cpp firmware/project8_secure_lock/drivers_hw.cpp firmware/project8_secure_lock/fsm.cpp firmware/project8_secure_lock/security_hash.cpp -o tools/pc_driver_tester/driver_test.exe
.\tools\pc_driver_tester\driver_test.exe
```
17 Aralık'tan beri `config.h` içinde `USE_MOCK_DRIVERS` varsayılan olarak `0`'dır, yani gerçek donanım sürücüleri kullanılır (`proteus/` içindeki `.hex` de böyle derlendi). Mock sürücülerle test etmek için değeri `1` yapın. RAM kullanımı %36'dır (755 / 2048 bayt). `STATUS` komutu ayrıca `stack_min_free` alanını döndürür: açılıştan beri stack'in hiç dokunmadığı en az boş RAM (bayt). Firmware'e yeni sabit metin eklerken düz `"..."` yerine `FS("...")` kullanın, yoksa metin SRAM'e kopyalanır (ayrıntılar `CHANGES.md`, 17 Aralık).

---

## 5. Git Çalışma Kuralları
1. **Proteus `.pdsprj` Dosyası:** İkili/XML yapıda olduğu için çakışmaları önlemek adına `.pdsprj` dosyasını **yalnızca Student 1** düzenleyip pushlamalıdır.
2. **`delay()` Yasağı:** Rubrik gereği hiçbir sürücü veya fonksiyonda bloklayıcı `delay()` kullanılmamalıdır (`millis()` tabanlı durum makineleri kullanılmalıdır).
3. **LLM Kayıtları:** Kod yazarken ChatGPT/Claude/Gemini'den aldığınız hatalı çıktıları ve yaptığınız düzeltmeleri ekran görüntüsüyle `docs/` altına not edin (raporda en az 2 örnek zorunlu).
