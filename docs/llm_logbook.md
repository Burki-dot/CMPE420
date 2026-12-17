# LLM Engineering Logbook (Student 4 — Ata, Ekip Katkılarıyla)

Bu doküman, [llm_usage_rules.md](file:///C:/Users/atamt/OneDrive/Masaüstü/Random/School/Study%20Antigravity/CMPE420/docs/llm_usage_rules.md) uyarınca raporda (Bölüm 8) yer alacak gerçek **Prompt → LLM Çıktısı → Yakalanan Bug → Mimari Düzeltme** döngülerini kaydeder.

> **Kural:** Raporda en az **2 gerçek** döngü yer almalıdır ve her birinin Proteus veya test çıktısı kanıtı (ekran görüntüsü) bulunmalıdır. Aşağıda repodaki gerçek geliştirme geçmişinden doğrulanan kayıtlar ve Proteus ekran görüntüsü için ayrılmış alanlar yer alır.

---

## Döngü 1 — Ajan Bağımlılığı, Zayıf Özet (FNV-1a) ve Tek Hatada Kilitleme Bug'ı

- **Kaynak:** [CHANGES.md](file:///C:/Users/atamt/OneDrive/Masaüstü/Random/School/Study%20Antigravity/CMPE420/CHANGES.md) (13 Aralık incelemesi)
- **Başlangıç Prompt / Tasarım:**
  > *"ATmega328P üzerinde çalışan PIN kilidi FSM'i, PIN hashing ve Python ajanı haberleşmesi üret; ajan çevrimdışıysa fail-closed kalsın."*
- **LLM / İlk Sürüm Çıktısındaki Hatalar:**
  1. **Ajan bağımlılığı (Fail-Closed):** Firmware doğru PIN sonrası `{"cmd":"GRANT"}` gelmezse `2.5 s` sonra erişimi reddediyordu. Bu durum temel projeyi (100 puan) ajana bağımlı kılıyor, Test `T14`ü ve `Invariant I6`'yı (ajan kapıyı açamaz, sadece sıkılaştırabilir) bozuyordu.
  2. **Kriptografik olmayan hash:** `FNV-1a` (32-bit) kullanılmıştı; brute-force ve çarpışmaya açıktı.
  3. **Tek yanlış OTP'de anında kilit & 960 s tavan:** Yanlış tek OTP doğrudan kilitleme seviyesini artırıyordu ve tavan `960 s` hesaplanmıştı (`900 s` yerine).
- **Mimari Düzeltme:**
  - `security_hash.cpp` içinde `PROGMEM` sabitli FIPS 180-4 **Salted SHA-256** (128-bit) + sabit zamanlı XOR-OR karşılaştırmaya geçildi.
  - Ajan protokolü `HB ↔ ACK` + `ALLOW / OTP / LOCKOUT` (`1.5 s` pencere) modeline çevrildi; ajan offline veya sessizse temel PIN kuralları çalışır hale getirildi.
  - Hata sayımı `register_failure()` altında birleştirildi ve `MAX_LOCKOUT_SEC = 900` uygulandı.
- **Doğrulama:** `pc_fsm_sim.exe --selftest` (**30/30 geçti**).

---

## Döngü 2 — Watchdog Süresi (`2 s` vs `1 s`) ve `MCUSR` Sıfırlama Hatası + SRAM %87 Taşma Riski

- **Kaynak:** [project8_secure_lock.ino](file:///C:/Users/atamt/OneDrive/Masaüstü/Random/School/Study%20Antigravity/CMPE420/firmware/project8_secure_lock/project8_secure_lock.ino), [yapilmasigerekenler.md](file:///C:/Users/atamt/OneDrive/Masaüstü/Random/School/Study%20Antigravity/CMPE420/yapilmasigerekenler.md), [safety.cpp](file:///C:/Users/atamt/OneDrive/Masaüstü/Random/School/Study%20Antigravity/CMPE420/firmware/project8_secure_lock/safety.cpp)
- **Başlangıç Prompt / İlk Kod:**
  > *"ATmega328P için `avr/wdt.h` ile watchdog başlatma ve INT0 acil çıkış kesmesi yaz."*
- **Yakalanan Buglar:**
  1. **Reset nedeni kaybı & reset döngüsü riski:** `safety_wdt_init()` fonksiyonu `MCUSR &= ~(1U << WDRF)` yapmadan önce `MCUSR` değerini okumuyordu (dolayısıyla boot'ta `WDT_RESET` tespit edilemiyordu) ve `drivers_init()` öncesinde `wdt_disable()` çağrılmıyordu. Ayrıca spec `1 s` (`WDTO_1S`) isterken `WDTO_2S` seçilmişti.
  2. **ATmega328P 2 KB SRAM baskısı (Proteus bulgusu, 16 Aralık):** `yapilmasigerekenler.md` kaydına göre derleme sonrası SRAM kullanımı **%87** seviyesine çıktı ve Proteus'ta PIN doğrulamasından sonra MCU çöktü.
- **Mimari Düzeltme:**
  - Watchdog ve `INT0` kodu [safety.h](file:///C:/Users/atamt/OneDrive/Masaüstü/Random/School/Study%20Antigravity/CMPE420/firmware/project8_secure_lock/safety.h) / [safety.cpp](file:///C:/Users/atamt/OneDrive/Masaüstü/Random/School/Study%20Antigravity/CMPE420/firmware/project8_secure_lock/safety.cpp) modülüne alındı; `setup()` en başında `safety_boot_capture()` ile `MCUSR` okunup `wdt_disable()` yapılıyor, `safety_wdt_init()` ise `WDTO_1S` kurup UART'a `WDT_RESET` bildiriyor.
  - SRAM sorunu Ada tarafından iki adımda çözüldü: ayrıntılar **Döngü 3**'te (%87 → %42 → %36).
- **Ekran Görüntüsü (Eklenecek):** `[Proteus / Arduino IDE derleme & Test T11 ekran görüntüsü buraya konacak]`

---

## Döngü 3 — SRAM %87 Taşması: PIN Kontrolünden Sonra Çökme (Ada, Student 3, 17 Aralık) → %42 → %36

- **Kaynak:** [CHANGES.md](../CHANGES.md) (17 Aralık), `interfaces.h`, `fsm.cpp`, `drivers_hw.cpp`, `drivers_mock.cpp`
- **Başlangıç Prompt / İlk Kod:**
  > *"ATmega328P için non-blocking FSM, LCD, UART JSON telemetrisi ve 24C04 sürücülerini yaz."* LLM, LCD satırları, durum ve olay adları, JSON anahtarları ve `snprintf` formatları için her yerde düz `"..."` string literal'leri kullandı.
- **Problem (ne görüldü):** Gerçek sürücülerle (`USE_MOCK_DRIVERS 0`) yapılan derlemede global değişkenler **1789 / 2048 bayt (%87)** yer kaplıyordu; Arduino IDE *"Low memory available, stability problems may occur"* uyarısı verdi. Stack için sadece **259 bayt** kalıyordu. Proteus'ta MCU **her PIN kontrolünden sonra çöküyordu**.
- **Sebep (neden oldu):** AVR'de (Harvard mimarisi) her string literal açılışta flash'tan **SRAM'deki `.data` bölümüne kopyalanır**. `avr-size` / `avr-objdump` ile bakınca `.data` bölümünün **1076 bayt** olduğu ve büyük kısmının metin olduğu görüldü. PIN doğrulamasında çalışan SHA-256 (`sha256_compress` + `security_hash_pin`) stack'te ~200+ bayt kullanıyor. Bu yüzden stack, global değişkenlerin üzerine yazıyor (stack/heap çakışması) ve MCU çöküyordu.
- **Mimari Düzeltme (nasıl çözüldü):**
  - `interfaces.h` içine `fstr_t` tipi ve `FS("...")` makrosu eklendi. AVR'de `PSTR` ile metin flash'ta kalır; tip `const __FlashStringHelper*` olduğu için derleyici RAM ve flash string'lerini karıştırmaya izin vermez. PC test araçlarında hepsi düz `const char*` olur, yani PC kodu değişmez.
  - Flash'tan okuyan yardımcı makrolar eklendi: `SNPRINTF_FS` (`snprintf_P`), `STRSTR_FS` / `STRCMP_FS` (`strstr_P` / `strcmp_P`), `FS_COPY` (`strncpy_P`), `FS_CHAR` (`pgm_read_byte`).
  - `uart_send_event_notice`, `uart_send_heartbeat` ve `fsm_get_state_name` artık `fstr_t` kullanıyor. `lcd_set_lines()` için flash versiyonları eklendi: metni 17 baytlık geçici bir stack tamponuna kopyalıp RAM versiyonunu çağırırlar, kalıcı SRAM kullanmazlar.
  - `fsm.cpp`, `drivers_hw.cpp` ve `drivers_mock.cpp` içindeki tüm sabit metinler flash'a taşındı. FSM mantığı değişmedi. **(Adım 1: %87 → %42)**
  - **Adım 2 (−122 bayt):**
    - `FsmContext` içindeki `deny_line1/2` kopyaları kaldırıldı (−34 B); LCD sürücüsü bu satırları zaten tutuyor.
    - GCC'nin `switch` ifadelerinden SRAM'de oluşturduğu `CSWTCH` işaretçi tabloları `NO_SWITCH_TABLE` ile engellendi (−50 B).
    - Keypad pin ve tuş tabloları `PROGMEM`'e alındı (−19 B).
    - Tuş FIFO'su 8'den 4 slota indirildi (−20 B).
    - **(Adım 2: %42 → %36)**
  - Bilerek değiştirilmeyenler: 64 baytlık UART satır tamponu (ajan protokolünün `< 64` bayt sınırı buna bağlı) ve Serial / Wire kütüphane tamponları.
- **Sonuç / Doğrulama:**
  - Gerçek sürücüler: SRAM **1789 → 877 bayt (%87 → %42)** (Adım 1), sonra **877 → 755 bayt (%42 → %36)** (Adım 2). Flash %67, stack için **1293 bayt** boş. Mock: %28.
  - `--warnings all` ile hiç uyarı yok; `.data` bölümünde metin kalmadı.
  - `USE_MOCK_DRIVERS 0` ile yeni `.hex` derlenip `proteus/` klasörüne kondu.
  - **Ölçüm eklendi (stack painting):** Açılışta boş RAM (şu an 1292 B) `0xC5` deseniyle dolduruluyor. `STATUS` komutu, hiç dokunulmamış bayt sayısını `stack_min_free` olarak bildiriyor; bu, resetten beri en az boş RAM miktarı (high-water mark). Tepe stack kullanımı = 1292 − `stack_min_free`. RAM maliyeti 0 B, flash +86 B.
  - **Doğrulama:** PC testleri (`pc_fsm_sim.exe` **30/30**, `driver_test.exe` **47/47**) geçti; Proteus üzerinde tüm ağır senaryolar sonrası `STATUS` komutu **`stack_min_free = 927 B`** (tepe stack = `365 B / 1292 B`) döndürdü ve hiçbir çökme yaşanmadı.
- **Ders:** LLM masaüstü C gibi kod yazdı ve 2 KB SRAM sınırını hesaba katmadı. AVR'de her sabit metin `PROGMEM` / `F()` / `PSTR` ile flash'ta tutulmalı ve her derlemede RAM yüzdesi kontrol edilmeli.
- **Ekran Görüntüsü:** `[Arduino IDE derleme çıktısı (Ada'dan)]` + `[Proteus: T1 PIN sonrası çökme yok (alındı)]` + `[Proteus: STATUS → stack_min_free=927B (alındı)]`

---

## Döngü 4 — Proteus Seri Port Yavaşlamasında `readline()` Yarım JSON Satırı Bölünme Bug'ı (Ata, Student 4, 17 Aralık)

- **Kaynak:** [sentry_agent.py](file:///C:/Users/atamt/OneDrive/Masaüstü/Random/School/Study%20Antigravity/CMPE420/ai_agent/sentry_agent.py) (`reader_loop`)
- **Başlangıç Prompt / İlk Kod:**
  > *"Python `pyserial` ile `9600 baud` seri portu `timeout=0.1` ile açıp `ser.readline()` ile satır satır JSON oku."*
- **Proteus'ta Görülen Bug:**
  - İlk canlı Proteus bağlantısında AVR'den gelen tek bir log satırı ortadan ikiye bölündü:
    ```text
    [AVR RAW] {"type":"LOG","seq":34,"t":1,"evt":"AGENT_ONLINE","det":0,"mem":"EXT
    [AVR] }
    ```
- **Sebep:** `pyserial`'da `ser.readline()`, `\n` karakteri henüz gelmemiş olsa bile `timeout=0.1` (100 ms) dolduğunda o ana kadar biriken yarım parçayı döndürür. Proteus simülasyonu gerçek zamandan yavaş aktığı için `9600 baud` JSON satırı `100 ms` içinde tamamlanamadı ve yarım kesildi. Bu durum `AUTH_REQ` paketinde yaşansaydı ajan JSON'ı parse edemeyecekti.
- **Mimari Düzeltme:**
  - `SentryAgentSession.reader_loop()` içinde `bytearray` tabanlı bir satır tamponu (`rx_buf`) eklendi; yalnızca `b"\n"` karakteri görüldüğünde tam satır ayrıştırılıp `handle_avr_line()` fonksiyonuna iletiliyor (ayrıca `\n` olmadan `2048` baytı aşan çöp veriye karşı taşma koruması eklendi).
- **Sonuç / Doğrulama:**
  - `sentry_agent.py --selftest` içine bölünmüş parça (`b'{"type":"HB","st":"ID'` + `b'LE","tier":0}\r\n'`) testi eklendi (**6/6 geçti**).
  - Ardından Proteus'ta kesintisiz 13 girişlik canlı oturum (`agent_log.csv`) ve `T1–T14` (`T11` hariç) testlerinde hiçbir bölünmüş JSON satırı görülmedi.
- **Ekran Görüntüsü:** `[İlk canlı Proteus testinde yarım bölünen seq=34 JSON çıktısı (alındı) + düzeltme sonrası temiz 13 girişlik oturum (alındı)]`
