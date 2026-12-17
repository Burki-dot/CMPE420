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
  - Firmware metinlerinin `F("...")` ile flash'a alınması ve tamponların küçültülmesi Ada/Burak ile koordine edildi (~%70 SRAM hedefi).
- **Ekran Görüntüsü (Eklenecek):** `[Proteus / Arduino IDE derleme & Test T11 ekran görüntüsü buraya konacak]`

---

## Döngü 3 — (Proteus Entegrasyon Testinden Eklenecek)

- **Prompt:** *(İlay'ın yeni `.hex` + `sentry_agent.py` entegrasyonu sırasında karşılaşılan gerçek bir bug — örn. UART/COMPIM satır sonu, debounce veya I2C kurtarma)*
- **Proteus'ta Görülen Bug + Ekran Görüntüsü:** `[Ekran görüntüsü]`
- **Mimari Düzeltme:** `[Açıklama]`
