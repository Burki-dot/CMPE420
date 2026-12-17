# Technical Report Sections — Student 4 (Ata: QA, Safety, Host AI Agent & LLM Logbook)

Bu doküman, final teknik rapordaki (`report.pdf`, 6–10 sayfa) **Bölüm 1**, **Bölüm 6 (Ajan Kısmı)**, **Bölüm 7** ve **Bölüm 8** için hazır metin taslağıdır. Tüm sayısal değerler, protokol alanları ve test sonuçları repodaki kod ve 17 Aralık 2026 canlı Proteus koşusuyla birebir doğrulanmıştır.

---

## Section 1. Introduction and Threat Model (~0.5 page)

Gömülü erişim kontrol sistemleri hem fiziksel/donanımsal hatalara (I2C veri yolu kopması, güç kesintisi, takılı kalan tuş, acil çıkış ihtiyacı) hem de yazılımsal ve kriptografik saldırılara (tuş takımından kaba kuvvet denemesi, omuz sörfü ile ele geçirilen PIN, reset ile kilidi sıfırlama, EEPROM dökümü üzerinden çevrimdışı kırma veya zamanlama yan kanalı) karşı güvenli olmalıdır. Bu projede `ATmega328P` üzerinde çalışan, tek bir blocking `delay()` çağrısı içermeyen, 11 durumlu Moore-stili çıkışa sahip bir Timed Extended FSM (TEFSM) tabanlı kapı kilidi denetleyicisi geliştirilmiş ve +10 bonus kapsamında PC tarafında çalışan gözetleyici bir yapay zekâ ajanı (**Context-Aware Sentry**) ile entegre edilmiştir.

Temel tasarım ilkemiz **"donanımsal yetki ayrımı"dır**: yerel PIN doğrulama, kilitlenme süreleri, EEPROM denetim kayıtları ve kapı rölesi kontrolü tamamen `ATmega328P` üzerinde tutulur; host PC ajanı opsiyoneldir ve kapıyı tek başına asla açamaz, yalnızca tuşlama ritmi veya bağlamsal risk yükseldiğinde erişimi sıkılaştırabilir.

### Threat Model (`TH-1` – `TH-7`)

| ID | Saldırı / Hata Vektörü | Risk | Uygulanan Savunma |
|---|---|---|---|
| **TH-1** | Tuş takımından kaba kuvvet (Brute Force) | 4 haneli PIN ($10^4$) kilitsiz ~4.17 saatte denenebilir. | Her 3 hatalı denemede üstel kilitleme: $T_{\text{lock}}(k) = \min(30 \cdot 2^{k-1}, 900)\text{ s}$ (ortalama kırılma $\approx 17.5\text{ gün}$). |
| **TH-2** | Omuz sörfü / Ele geçirilmiş PIN / Bot girişi | Yetkisiz kişi doğru PIN'i öğrenip girmeye çalışır. | `5 ms` çözünürlüklü tuşlar arası uçuş süresi ($\Delta t_i$) skoru: $\Delta t_i < 45\text{ ms}$ bot kilidi (`LOCKOUT`), $2.0 \le R < 4.0$ ise dinamik 4 haneli CSPRNG `OTP` zorunluluğu. |
| **TH-3** | Güç kesme / `RESET` ile kilidi sıfırlama | Saldırgan `LOCKOUT` sırasında MCU'yu resetler. | `fail_count`, `lockout_tier` ve `lockout_active` `24C04` üzerinde A/B çift kopya + CRC-8 ile saklanır (`I4`). |
| **TH-4** | EEPROM okuma / Zamanlama yan kanalı | Düz metin PIN çalınması veya `memcmp` erken çıkış farkı. | `SHA-256(0x434D5045 || PIN)[0..15]`, dallanmasız 16 bayt XOR-OR karşılaştırma ve anında SRAM sıfırlama (`I5`). |
| **TH-5** | I2C veri yolu kesilmesi (`I2C_CUT`) | Harici `24C04` devre dışı bırakılıp kilidin atlatılması. | `0.5 s` ACK yoklaması + `Wire.setWireTimeout`; hata anında `FSM_SAFE_FAULT` (röle kapalı), loglar dahili AVR EEPROM'a düşer. |
| **TH-6** | UART çöp veri / Ajan çökmesi / Ajan istismarı | Hatalı JSON, kopan bağlantı veya sahte `ALLOW` enjeksiyonu. | `64 B` sınırlı parser (`T12`); ajan `3 s` sessizse `AGENT_OFFLINE` olur, kapıyı kendi başına açamaz (`I6`). |
| **TH-7** | Yazılım takılması / Acil tahliye ihtiyacı | Sonsuz döngüde rölenin açık kalması veya içeride mahsur kalma. | `1 s` Watchdog (`WDTO_1S`) + sürücüde `5.1 s` sert röle kesici (`I2`) + `D2 (INT0)` ile kilit bozmayan 10 s acil çıkış (`FSM_EMERGENCY`). |

---

## Section 6. Autonomous Context-Aware Sentry Agent (~1.5 pages, with Burak)

Python tarafındaki gözetleyici ajan (`ai_agent/sentry_agent.py` ve `ai_agent/sentry_model.py`), `COMPIM ↔ com0com` sanal seri köprüsü (`9600 baud, 8N1`) üzerinden **Sense → Reason → Act → Adapt** döngüsünü çalıştırır:

1. **Sense (`sentry_agent.py`):** AVR her `1 s`'de `{"type":"HB","st":...,"tier":...}` kalp atışı yollar; ajan `{"cmd":"ACK"}\n` ile yanıtlar. Kullanıcı doğru PIN'i girdiğinde AVR rakamları asla göndermeden yalnızca `5 ms` çözünürlüklü tuşlar arası süre dizisini (`AUTH_REQ`, ör. `dt=[816, 941, 746]`) yollar. Ajanın `reader_loop()` katmanı, Proteus simülasyonu gerçek zamandan yavaş aktığında `pyserial` `timeout=0.1` kaynaklı yarım satır bölünmesini önlemek için `\n` karakteri gelene kadar gelen baytları tamponlar.
2. **Reason (`sentry_model.py`):** İlk `5` gerçek girişte (`Enrollment`) kullanıcının her aralık için ortalama ($\mu_i$) ve standart sapması ($\sigma_i$) öğrenilir. Sonraki girişlerde normlaştırılmış sapma skoru $s$ ve bağlamsal risk skoru $R$ hesaplanır:
   $$s = \frac{1}{n} \sum_{i=1}^{n} \frac{|\Delta t_i - \mu_i|}{\max(\sigma_i, 25\text{ ms})}, \qquad R = w_1 s + w_2 \cdot \text{fails} + w_3 \cdot \text{off\_hours} \quad (w_1=1.0,\; w_2=0.5,\; w_3=1.0)$$
3. **Act:**
   - $R < 2.0 \implies$ `{"cmd":"ALLOW"}\n` (ek itiraz yok, kapı açılır).
   - $2.0 \le R < 4.0 \implies$ `{"cmd":"OTP","code":"XXXX"}\n` (`secrets` CSPRNG ile 4 haneli kod üretilir; ajan konsolunda `[PHONE SMS / 2FA OTP CHALLENGE]` olarak gösterilir ve keypad'den `20 s` içinde girilmesi istenir).
   - $R \ge 4.0$ veya $\exists i:\; \Delta t_i < 45\text{ ms} \implies$ `{"cmd":"LOCKOUT","sec":...}\n` (firmware formülünden kısa olamaz, `900 s` ile sınırlıdır).
4. **Adapt & Graceful Degradation:** Profil yalnızca doğrulanmış (`ALLOW` veya `OTP_GRANTED`) girişlerden sonra $\alpha = 0.1$ EMA ile güncellenir (`OTP` geçilmeden güncellenmez, zehirlenme önlenir). Ajan `Ctrl+C` ile kapatılırsa AVR `3 s` içinde `AGENT_OFFLINE` loglar ve temel PIN kurallarıyla kesintisiz çalışmaya devam eder.

### Canlı Proteus Oturumu Sonuçları (`agent_log.csv` — 13 Giriş)

17 Aralık canlı Proteus oturumunda (saat `22:48–22:52`, `off_hours = 1`) 13 ardışık doğrulanmış PIN girişi `ai_agent/agent_log.csv` dosyasına kaydedilmiş ve Şekil 6.1 üretilmiştir (`docs/agent_adaptation_plot.png`):
- **Giriş 1–5 (`Enrollment`):** Kullanıcı $\mu = [858.8, 922.4, 873.4]\text{ ms}$ civarında öğrenildi (`ALLOW`, `R = 1.0–1.5`).
- **Giriş 6, 7 ve 9 (`OTP`):** Ritim kasıtlı değiştirildiğinde $s \in \{1.84, 1.31, 2.63\} \implies R \in \{2.84, 2.31, 3.63\}$ hesaplandı ve ajan `OTP` zorunlu kıldı; doğru OTP sonrası kapı açıldı.
- **Giriş 8, 10–12 (`EMA Adaptation`):** Kullanıcı kendi ritmine döndüğünde $s$ skoru **`0.95 → 0.64 → 0.50`** seviyesine düşerek profilin EMA adaptasyonunu doğruladı (`ALLOW`).
- **Giriş 13 (`LOCKOUT`):** Son tuşta `2276 ms` anomali ile $s = 3.64 \implies R = 4.64 \ge 4.0$ oluştu ve ajan `60 s` `LOCKOUT` uyguladı.

> **[Figure 6.1: `docs/agent_adaptation_plot.png` buraya yerleştirilecek]**

---

## Section 7. Safety Invariants and Fault-Injection Test Results (~1 page)

### Safety Invariants (`I1`–`I7`)

- **I1:** Röle yalnızca `FSM_UNLOCKED` veya `FSM_EMERGENCY` durumlarında enerjilenebilir.
- **I2:** `FSM_UNLOCKED` en fazla `5.0 s` sürer; `drivers_hw.cpp` içindeki bağımsız `5.1 s` kesici FSM takılsa bile röleyi kapatır.
- **I3:** `FSM_LOCKOUT` durumunda tuş kuyruğu her `20 ms` adımda boşaltılır; hiçbir tuş kapıyı açamaz.
- **I4:** `fail_count`, `lockout_tier` ve `lockout_active` `24C04` üzerinde çift kopya + CRC-8 ile saklanır; `RESET` veya `D2 (INT0)` acil çıkışı aktif kilidi iptal edemez.
- **I5:** Düz metin PIN hiçbir zaman saklanmaz/gönderilmez; özet sonrası SRAM'den silinir (`security_zero_memory`).
- **I6:** Ajan kapıyı tek başına açamaz; yalnızca `OTP` veya `LOCKOUT` ile erişimi sıkılaştırabilir. *(OTP UART'tan simülasyon kolaylığı olarak açık geçer, doğrulama MCU'da yapılır.)*
- **I7:** Her güvenlik olayı `20 × 8 B` halka tampona `16-bit seq + CRC-8` ile yazılır; `head` işaretçisi tutulmadığı için yarım kalan yazım CRC ile elenir.

### Test Sonuçları Özeti (`T1`–`T14`, `T9` Kapsam Dışı)

Birim/PC doğrulamalarında `pc_fsm_sim.exe --selftest` (**30/30**), `driver_test.exe` (**47/47**), `sentry_model.py --selftest` (**7/7**) ve `sentry_agent.py --selftest` (**6/6**) tüm kontrolleri geçmiştir. Canlı Proteus doğrulaması:

| ID | Senaryo | Sonuç | Kanıt |
|---|---|---|---|
| **T1** | Doğru PIN (`1234#`) + `ALLOW` | **Geçti** | LCD `ACCESS GRANTED`, `+4.41 V`, `Enrollment 1/5–5/5`, `mem=EXT` |
| **T2** | 3x yanlış PIN (`1111#`) | **Geçti** | LCD `LOCKED [Tier 1] Wait: 26s`, `0.00 V`, `LOCKOUT_SEC val=30` |
| **T3** | T2 sonrası 3x yanlış PIN | **Geçti** | LCD `LOCKED [Tier 2] Wait: 57s`, `LOCKOUT_SEC val=60` |
| **T4** | `LOCKOUT` sırasında `RESET` | **Geçti** | Boot sonrası `LOCKOUT_SEC val=30`, LCD `LOCKED [Tier 1] Wait: 28s` |
| **T5** | `DUMP` (en yeni 20 kayıt) | **Geçti** | Virtual Terminal + ajan konsolunda `#1 seq=28`..`#20 seq=47` |
| **T6** | Yazma ortası güç kesintisi (torn write) | **Geçti** | `driver_test.exe` (`47/47`, `-- Torn write [PASS]`) |
| **T7** | `I2C_CUT` (SCL) aç / kapa | **Geçti** | Açık: `FAULT: I2C/MEM`, `HW_FAULT_I2C`; kapalı: `EEPROM_RECOVERED` |
| **T8** | Tuşa `6 s` basılı tutma | **Geçti** | Tek basım, `evt=KEY_STUCK val=53` → `KEY_RELEASED val=0` |
| ~~**T9**~~ | ~~Reed switch~~ | **Çıkarıldı** | 20 Uno pini dolu; assignment BOM'da yok (`newthings.md`) |
| **T10** | Kilitte `D2 (INT0)` acil çıkış | **Geçti** | `EMERGENCY EXIT`, `+4.41 V`, süre sonunda `LOCKOUT_SEC val=30` dönüşü |
| **T11** | `HANG` (`WDTO_1S` + `WDT_RESET`) | **Bekliyor** | Kod hazır (`safety.cpp` + `HANG`); Proteus canlı doğrulaması yapılacak |
| **T12** | UART'ta 200 çöp byte | **Geçti** | `driver_test.exe` (`200 junk bytes dropped; STATUS still answers`) |
| **T13** | Düzensiz ritim → `OTP` (`5402#` / `1245#`) | **Geçti** | `CADENCE ALERT!`, yanlış OTP `OTP_FAIL` (kilit yok), doğru OTP `OTP_PASS` + `+4.41 V` |
| **T14** | Ajan kapatma (`Ctrl+C`) | **Geçti** | `AGENT_OFFLINE` sonrası `1234#` ile `ACCESS GRANTED` + `+4.41 V` |

> **Bellek / Stack Kanıtı:** Ağır senaryolar sonrası `STATUS` çıktısında `stack_min_free = 927 B` ölçülmüştür (`756 B` statik global, `1292 B` boş alan içinde tepe stack yalnızca `365 B`).

---

## Section 8. LLM Engineering Logbook (~1 page)

> Ayrıntılı tam kayıtlar [docs/llm_logbook.md](file:///C:/Users/atamt/OneDrive/Masaüstü/Random/School/Study%20Antigravity/CMPE420/docs/llm_logbook.md) içindedir. Rapora en az aşağıdaki **3 gerçek doğrulanmış döngü** (ekran görüntüleriyle birlikte) alınacaktır:

1. **Döngü 1 (Ajan Bağımlılığı & Kriptografik Olmayan Özet):** İlk taslaktaki fail-closed `GRANT` beklemesi, `FNV-1a` özeti, `960 s` tavanı ve tek yanlış OTP'de anında kilitleme hatası tespit edilip FIPS 180-4 Salted SHA-256 (`PROGMEM`), opsiyonel `ALLOW/OTP/LOCKOUT` protokolü (`1.5 s`), `900 s` tavan ve ortak `register_failure()` ile düzeltildi (`pc_fsm_sim`: 30/30).
2. **Döngü 3 (ATmega328P SRAM %87 Taşması → %36):** İlk sürümlerde düz string literal'leri sebebiyle gerçek sürücü derlemesi `1789 / 2048 B (%87)` SRAM tüketip PIN doğrulamasında stack taşmasına yol açıyordu. `FS("...")` flash string tipi, `NO_SWITCH_TABLE`, `PROGMEM` keypad tabloları ve `4` slot FIFO ile SRAM **`755 B (%36)`** seviyesine indirildi; Proteus'ta `STATUS` üzerinden `stack_min_free = 927 B` doğrulandı.
3. **Döngü 4 (Proteus Seri Hat Yavaşlığında `readline()` JSON Bölünmesi):** Canlı Proteus bağlantısında `pyserial` `timeout=0.1` nedeniyle tek bir JSON satırının (`seq=34`) iki parçaya bölündüğü (`... "mem":"EXT` + `}`) görüldü. `reader_loop()` içine `\n` gelene kadar bayt biriktiren `rx_buf` tamponu eklendi; `sentry_agent.py --selftest` (6/6) ve 13 girişlik canlı Proteus oturumuyla doğrulandı.
