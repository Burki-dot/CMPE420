# Technical Report Sections — Student 2 (Burak: Core Algorithm, TEFSM, Mathematical Models & Timing)

Bu doküman, final teknik rapordaki (`report.pdf`, 6–10 sayfa) **Bölüm 4 (~2 sayfa, Rubrik: 20 Puan Teorik Modelleme & FSM + 25 Puan Kod Mimarisi)** ve **Bölüm 6 (Biyometrik Risk & EMA Matematiksel Formülasyonu — Ata ile ortak)** için doğrudan rapora aktarılmaya hazır metin taslağıdır. Tüm sabitler, protokol mesajları ve bellek/zamanlama rakamları 18 Aralık 2026 dondurulmuş firmware (`756 B` SRAM, `21,864 B` Flash) ve canlı Proteus simülasyon kanıtlarıyla birebir uyumludur.

---

## Section 4. Theoretical Modeling, Timed Extended FSM Design, and Timing Analysis (~2 pages)

### 4.1 Formal Timed Extended Automaton (TEFSM) Architecture

Kapı erişim denetleyicisi, bloklayıcı `delay()` çağrıları içermeyen zaman-tetiklemeli bir süper döngü üzerinde koşan **11 durumlu, Moore-stili çıkışlı bir Timed Extended Finite State Machine (TEFSM)** $\mathcal{M} = (S, s_0, V, \Sigma, G, \delta, \lambda)$ olarak modellenmiştir:

- **Durum Kümesi ($S$):** $\{\text{BOOT},\, \text{IDLE},\, \text{PIN\_ENTRY},\, \text{VERIFY\_LOCAL},\, \text{AGENT\_WAIT},\, \text{OTP\_ENTRY},\, \text{UNLOCKED},\, \text{DENIED},\, \text{LOCKOUT},\, \text{SAFE\_FAULT},\, \text{EMERGENCY}\}$ ($s_0 = \text{BOOT}$).
- **Moore Çıkış Fonksiyonu ($\lambda: S \to \{0, 1\}$):** Kapı kilit rölesi (`PB4 / D12`) geçiş kenarlarına değil, yalnızca aktif duruma bağlıdır:
  $$\lambda(s) = \begin{cases} 1 \ (\text{HIGH}), & s \in \{\text{UNLOCKED},\ \text{EMERGENCY}\} \\ 0 \ (\text{LOW}), & s \notin \{\text{UNLOCKED},\ \text{EMERGENCY}\} \end{cases}$$
  `fsm.cpp` içindeki merkezi `transition_to(next_state)` fonksiyonu, hedef durum bu iki durumdan biri değilse röleyi koşulsuz kapatır (`Invariant I1`).
- **Genişletilmiş Durum Değişkenleri ($V$):**
  - *Kalıcı (`24C04` EEPROM üzerinde A/B çift kopya + CRC-8):* 128-bit PIN özeti `pin_hash[16]`, ardışık hata sayacı `fail_count` $\in \{0, 1, 2\}$, üstel kilit kademesi `lockout_tier` $k \in \{0, \dots, 6\}$ ve aktif kilit bayrağı `lockout_active` $\in \{0, 1\}$.
  - *Uçucu (SRAM, doğrulama sonrası sıfırlanan):* `pin_buf[7]`, `5 ms` çözünürlüklü tuşlar arası uçuş süreleri $\mathbf{\Delta t} = [\Delta t_1, \dots, \Delta t_{L-1}]$, `expected_otp[5]` ve `otp_buf[5]`.
- **Harvard Bellek Optimizasyonu (`SRAM %87 → %36`):** `ATmega328P` üzerindeki 2 KB SRAM sınırını korumak için tüm sabit LCD metinleri, JSON anahtarları ve durum isimleri `FS("...")` (`PROGMEM`) makrolarıyla Flash bellekte tutulmuş, GCC'nin SRAM'e kopyaladığı `CSWTCH` sıçrama tabloları `NO_SWITCH_TABLE` ile engellenmiştir. Sonuç olarak tüm gerçek sürücüler aktifken statik SRAM tüketimi **`756 / 2048 B (%36)`** seviyesindedir ve canlı Proteus `STATUS` sorgusunda en düşük boş yığın alanı **`stack_min_free = 927 B`** (tepe stack kullanımı yalnızca `365 B`) olarak ölçülmüştür.

> **[Figure 4.1: `docs/project8_tefsm_11states.drawio` / `docs/tefsm_11states_diagram.svg` (11-State TEFSM Diagram) buraya yerleştirilecek]**

### 4.2 Formal State Transition and Guard Table

Her `20 ms` FSM adımında durum `switch` bloğuna girmeden önce iki küresel gözetleyici koruma (supervisory guard) kontrol edilir: (1) `D2 (INT0)` acil çıkış kesmesi geldiyse `BOOT` dışındaki her durumdan anında `EMERGENCY` durumuna geçilir; (2) `SCL` hattındaki `I2C_CUT` anahtarı açıldığında veya `24C04` NACK döndürdüğünde (`!eeprom_is_healthy()`) sistem derhal `SAFE_FAULT` durumuna geçerek röleyi kilitler.

| Kaynak Durum | Olay / Zamanlama Koruması (Guard) | Hedef Durum | Yürütülen Eylem (Action) |
|---|---|---|---|
| `BOOT` | A/B CRC geçerli $\land$ `lockout_active == 0` | `IDLE` | `BOOT` (ve `WDRF` varsa bir kez `WDT_RESET`) logla |
| `BOOT` | A/B CRC geçerli $\land$ `lockout_active == 1` | `LOCKOUT` | Tam $T_{\text{lock}}(k)$ süresini başlat (`Invariant I4`) |
| `BOOT` | I2C hatası veya her iki Auth kopyası bozuk | `SAFE_FAULT` | Röle `LOW`, dahili AVR EEPROM'a `HW_FAULT_I2C` yaz |
| `IDLE` | Rakam `[0-9]` (`keypad_pop_key_timed`) | `PIN_ENTRY` | `pin_buf[0] = key`, `last_key_ms = press_ms` |
| `PIN_ENTRY` | Rakam `[0-9]` $\land$ `pin_len < 6` | `PIN_ENTRY` | $\Delta t_i = t_{\text{press}} - t_{\text{last}}$ kaydet, LCD `****` maskele |
| `PIN_ENTRY` | `*` tuşu | `IDLE` | `pin_buf` ve `dt_ms` tamponlarını SRAM'den sil |
| `PIN_ENTRY` | $t_{\text{now}} - t_{\text{last}} \ge 10\text{ s}$ veya (`#` $\land$ `pin_len < 4`) | `DENIED` | Tamponları temizle, `1.8 s` uyarı mesajı göster |
| `PIN_ENTRY` | `#` tuşu $\land$ $4 \le \text{pin\_len} \le 6$ | `VERIFY_LOCAL` | Salted SHA-256 doğrulama adımına geç |
| `VERIFY_LOCAL` | Özet uyuşmadı $\land$ `fail_count + 1 < 3` | `DENIED` | `fail_count++` kaydet, `PIN_WRONG` logla (`Attempt n of 3`) |
| `VERIFY_LOCAL` | Özet uyuşmadı $\land$ `fail_count + 1 == 3` | `LOCKOUT` | Doğrudan kilit ekranı: `tier++`, `lockout_active=1`, `LOCKOUT_START` |
| `VERIFY_LOCAL` | Özet eşleşti $\land$ `!agent_online` | `UNLOCKED` | Temel kurallar: sayaçları sıfırla, `GRANT` logla, `5 s` röle aç |
| `VERIFY_LOCAL` | Özet eşleşti $\land$ `agent_online` | `AGENT_WAIT` | `AUTH_REQ` (yalnızca $\mathbf{\Delta t}$, rakamsız) gönder |
| `AGENT_WAIT` | `ALLOW` veya `1.5 s` sessizlik veya bağlantı koptu | `UNLOCKED` | Ajan itiraz etmedi → `GRANT` logla, `5 s` röle aç |
| `AGENT_WAIT` | `OTP` komutu geldi | `OTP_ENTRY` | 4 haneli kodu kaydet, `OTP_CHALLENGE` logla (`CADENCE ALERT!`) |
| `AGENT_WAIT` | `LOCKOUT` komutu geldi | `LOCKOUT` | `tier++`, $\min(\max(T_{\text{lock}}(k), \text{sec}), 900)\text{ s}$ uygula (`I6`) |
| `OTP_ENTRY` | `#` $\land$ sabit zamanlı 4 haneli OTP eşleşti | `UNLOCKED` | `OTP_GRANTED` logla, sayaçları sıfırla, `5 s` röle aç |
| `OTP_ENTRY` | Yanlış OTP veya `20 s` süre aşımı | `DENIED` / `LOCKOUT` | `register_failure()`: 1 hata sayılır (`3` olursa `LOCKOUT`) |
| `UNLOCKED` | $t_{\text{now}} - t_{\text{enter}} \ge 5.0\text{ s}$ | `IDLE` | Röle `LOW` (ek olarak sürücüde `5.1 s` bağımsız kesici, `I2`) |
| `DENIED` | $t_{\text{now}} - t_{\text{enter}} \ge 1.8\text{ s}$ | `IDLE` | Bu sırada basılan tuşlar yoksayılır, ardından `IDLE` |
| `LOCKOUT` | $t_{\text{now}} - t_{\text{enter}} \ge T_{\text{lock}}(k)$ | `IDLE` | Tuşlar boşaltılır (`I3`); bitince `lockout_active=0`, `LOCKOUT_END` |
| `EMERGENCY` | $t_{\text{now}} - t_{\text{enter}} \ge 10.0\text{ s}$ | `LOCKOUT` / `IDLE` | Röle her adımda tazelenir; bitince aktif kilit varsa `LOCKOUT`'a döner |
| `SAFE_FAULT` | Her `1.0 s`'de `eeprom_probe_recovery() == true` | `BOOT` | `HW_RECOVERED` logla; `BOOT` üzerinden önceki kilit durumunu koru |

> **Tasarım Notu (Reset / Hata Sonrası Tam Süre Yeniden Başlatma):** EEPROM hücrelerini her saniye yazıp aşındırmamak için `LOCKOUT` sırasında kalan saniye EEPROM'a yazılmaz; yalnızca `lockout_active = 1` ve `lockout_tier` saklanır. Kilit sırasında `RESET` atılırsa veya `I2C_CUT` hatası giderilirse geri sayım ilgili kademenin tam süresinden ($30\text{ s}, 60\text{ s}, \dots$) yeniden başlar; bu güvenli tarafta kalan (asla süreyi kısaltmayan) bir tasarımdır.

---

### 4.3 Mathematical Security, Plant, and Endurance Models

**1. Üstel Geri Çekilme (Exponential Back-Off) Kontrol Yasası:**
Son başarılı girişten itibaren her 3 başarısız deneme serisinde ($k \ge 1$) kilitlenme süresi ikiye katlanır ve `900 s` (`15 dk`) tavanında doyuma ulaşır:

$$T_{\text{lock}}(k) = \min\left(30 \cdot 2^{k - 1},\ 900\right)\text{ s}$$

($k=1 \to 30\text{ s}$, $k=2 \to 60\text{ s}$, $k=3 \to 120\text{ s}$, $k=4 \to 240\text{ s}$, $k=5 \to 480\text{ s}$, $k \ge 6 \to 900\text{ s}$).

**2. Kaba Kuvvet (Brute-Force) Kırılma Süresi Analizi:**
4 haneli PIN uzayında ($N = 10^4$) rastgele aramada beklenen ortalama deneme sayısı $N / 2 = 5\,000$'dir. Deneme başına ortalama `3 s` tuşlama süresiyle:
- *Kilitlemesiz sistem:* $T_{\text{no-lock}} = 5\,000 \times 3\text{ s} = 15\,000\text{ s} \approx \mathbf{4.17\text{ saat}}$.
- *Üstel kilitlemeli sistemimiz:* $5\,000$ deneme $\lfloor 5\,000 / 3 \rfloor = 1\,666$ kilitlenme tetikler. İlk 5 kademe toplam $30 + 60 + 120 + 240 + 480 = 930\text{ s}$ tutar; kalan $1\,661$ kilitlenme `900 s` tavanında gerçekleşir:

$$T_{\text{attack, 4-digit}} \approx 15\,000 + 930 + 1\,661 \times 900 = 1\,510\,830\text{ s} \approx \mathbf{17.5\text{ gün}}$$

Sistemin desteklediği 6 haneli PIN ($N = 10^6$, ortalama $500\,000$ deneme) seçildiğinde beklenen süre $T_{\text{attack, 6-digit}} \approx 1.51 \times 10^8\text{ s} \approx \mathbf{4.79\text{ yıl}}$ olur.

**3. Fiziksel Eyleyici (Plant) Modeli — Röle Bobini RL Dinamiği ve Flyback Sönümleme:**
Kapı karşılığı rölesinin bobini seri endüktans $L$ ve dirençten $R$ oluşan birinci dereceden sürekli-zamanlı bir RL devresidir:

$$L \frac{di(t)}{dt} + R\,i(t) = V_{\text{coil}} \cdot u(t) \implies i(t) = \frac{V_{\text{coil}}}{R}\left(1 - e^{-t/\tau}\right), \quad \tau = \frac{L}{R}$$

Proteus DC Voltmetre ölçümünde `BC547` iletimdeyken ($V_{CE(\text{sat})} \approx 0.59\text{ V}$) bobin üzerinde $V_{\text{coil}} = +4.41\text{ V}$ (kilitliyken `0.00 V`) doğrulanmıştır. Transistör kesime gittiğinde ($di/dt \ll 0$) oluşan endüktif gerilim sıçraması $v_L(t) = L \frac{di}{dt}$, bobine ters paralel bağlı `1N4007` diyotu tarafından $+5\text{ V} + 0.7\text{ V}$ seviyesinde kırpılarak sürücü transistörü korunur.

**4. EEPROM Halka Tampon (Ring Buffer) Aşınma Ömrü:**
`24C04` üzerindeki `20 × 8 B` denetim halkasında sabit bir `head` hücresi yazılmaz; açılışta en yüksek geçerli `16-bit seq` taranarak yazma konumu bulunur. Böylece yazma yükü $M = 20$ slota eşit dağılır. Günlük $e = 200$ olay için hücre ömrü $E$ cinsinden beklenen dayanım:

$$\text{Lifetime}_{\text{days}} = \frac{E \cdot M}{e}$$

Dahili AVR EEPROM ($E = 10^5$) için **`10,000 gün` ($\approx$ 27.4 yıl)**, harici `24C04` ($E = 10^6$) için **`100,000 gün` ($\approx$ 273.9 yıl)** güvenli çalışma ömrü elde edilir.

**5. Kriptografik Salted SHA-256 ve Sabit Zamanlı Doğrulama:**
PIN doğrulaması 32-bit statik tuz ($S = \text{0x434D5045}$, big-endian) ile FIPS 180-4 **SHA-256** üzerinden hesaplanır ve ilk 16 bayt (128-bit) saklanır:

$$H = \text{SHA-256}(S \,\|\, \text{PIN})[0..15]$$

Zamanlama yan kanal sızıntısını önlemek için `security_hash_equal()` fonksiyonu erken çıkışlı `memcmp` yerine 16 baytın tamamını sabit komut sayısında tarar: $\Delta = \big\|_{i=0}^{15} (H_{\text{cand}}[i] \oplus H_{\text{stored}}[i])$, ardından hem `pin_buf` hem de `candidate_hash` `volatile` işaretçi üzerinden sıfırlanır (`I5`).

---

### 4.4 Cooperative Superloop Timing Budget and Wrap-Around Safety

Paralel LCD (6 pin), 4x3 keypad (7 pin), UART (2 pin), I2C (2 pin), röle, buzzer ve `D2 (INT0)` acil çıkış butonu `ATmega328P`'nin tüm 20 G/Ç pinini kullandığından ayrı bir debug pini ayrılmamış; zamanlama doğrulaması Proteus üzerinde doğrudan fonksiyonel hatlara bağlanan **Dijital Osiloskop (`PB4 / RELAY_CMD` ve `COIL_LOW`)** ve **Logic Analyzer (`ROW1–ROW4`, `SDA`, `SCL`, `MCU_TX`)** ile gerçekleştirilmiştir.

| İşbirlikçi Görev | Periyot ($T_i$) | Tahmini WCET ($C_i$) | CPU Yükü ($C_i / T_i$) | Doğrulama Yöntemi |
|---|---|---|---|---|
| `keypad_scan_task` | `5 ms` | `~0.08 ms` | `%1.6` | 4 ardışık tarama = `20 ms` debounce, `5 ms` $\Delta t$ çözünürlüğü |
| `uart_poll_task` | `10 ms` | `~0.35 ms` | `%3.5` | `32 B`/adım bütçe; `DUMP` adım başına `1` kayıt basar |
| `actuator_update_task` | `10 ms` | `~0.02 ms` | `%0.2` | Osiloskopta `5.0 s` röle darbesi (`5.1 s` sert kesici) |
| `fsm_update_task` | `20 ms` | `~0.45 ms` (`#` anında SHA-256 ile `~1.8 ms`) | `%2.3` | 16 kelimelik kayan SHA-256 mesaj çizelgesi (tek blok) |
| `lcd_refresh_task` | `200 ms` | `~1.40 ms` (yalnızca kirli satırda) | `%0.7` | Değişmeyen ekranda `0 ms` G/Ç maliyeti |
| `uart_send_heartbeat` | `1000 ms` | `~0.05 ms` | `<%0.1` | Logic Analyzer `MCU_TX` ve ajan `HB ↔ ACK` akışı |
| **Toplam Süper Döngü** | — | **Normal `~2.35 ms` / Tepe `< 4.0 ms`** | **`~%8.4`** | **`1.0 s` (`WDTO_1S`) Watchdog sınırının `>250x` altında** |

**`millis()` 49.7 Gün Taşma (Wrap-Around) İspatı:** Tüm periyodik görevler ve durum zaman aşımları işaretsiz 32-bit (`uint32_t`) çıkarma ile `(now_ms - start_ms) >= period_ms` biçiminde kodlanmıştır. Modüler $2^{32}$ aritmetiğinde `millis()` sayacı `0xFFFFFFFF`'ten `0x00000000`'a sıfırlansa bile işaretsiz fark gerçek geçen süreyi bit düzeyinde hatasız verir.

---

## Section 6 Eki — Biyometrik Ritim ve EMA Adaptasyon Parametre Özeti (Ata'nın Bölüm 6 Metniyle Birleştirilecek Tablo)

`ai_agent/sentry_model.py` içerisindeki karar ve adaptasyon motorunun raporda referans verilecek kesin parametreleri:

| Parametre | Kod Sabiti (`sentry_model.py`) | Değer | Rolü |
|---|---|---|---|
| Kayıt Örnek Sayısı | `DEFAULT_ENROLL_SAMPLES` | `5` gerçek giriş | $(\mu_i, \sigma_i)$ başlangıç profilini çıkarır |
| Standart Sapma Tabanı | `SIGMA_FLOOR_MS` | `25.0 ms` | Çok tutarlı yazımlarda sıfıra bölmeyi / aşırı $Z$ skorunu önler |
| İnsanüstü Bot Eşiği | `MIN_HUMAN_DT_MS` | `< 45 ms` | Betik/bot enjeksiyonunu yakalayıp doğrudan `LOCKOUT` üretir |
| Risk Ağırlıkları | `w1, w2, w3` | `1.0, 0.5, 1.0` | $R = 1.0\,s + 0.5\,\text{fails} + 1.0\,\text{off\_hours}$ (`07:00–20:00` dışı) |
| Karar Eşikleri | `OTP` / `LOCKOUT` | `2.0` / `4.0` | $R < 2 \to$ `ALLOW`, $2 \le R < 4 \to$ 4 haneli `OTP`, $R \ge 4 \to$ `LOCKOUT` |
| EMA Öğrenme Hızı | `EMA_ALPHA` | `0.10` (`OTP_GRANTED` sonrası `0.05`) | Yalnızca doğrulanmış girişlerde $\mu_i, \sigma_i$ profilini günceller |
