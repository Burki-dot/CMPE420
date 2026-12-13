# Formal Timed Extended FSM (TEFSM) & Matematiksel Modelleme (Student 2)

Bu doküman, teknik rapordaki **1. Kategori: Theoretical Modeling & FSM Design (20 Puan)** ve **3. Kategori: Embedded Code Architecture (25 Puan)** bölümlerinin referans kaynağıdır.

---

## 1. Formal Durum Geçiş Diyagramı

Sistem $\mathcal{M} = (S, s_0, V, \Sigma, G, \delta)$ olarak tanımlanmış **11 durumlu bir Timed Extended Automaton** mimarisindedir.

```mermaid
stateDiagram-v2
    [*] --> BOOT
    BOOT --> LOCKOUT : "lockout_active == 1 (Anti-Reset)"
    BOOT --> IDLE : "EEPROM OK & lockout_active == 0"
    BOOT --> SAFE_FAULT : "EEPROM / I2C Error"

    IDLE --> PIN_ENTRY : "Digit [0-9] (len=1, t0=now)"
    PIN_ENTRY --> PIN_ENTRY : "Digit [0-9] (len < 6, record dt)"
    PIN_ENTRY --> IDLE : "Key '*' (Scrub RAM)"
    PIN_ENTRY --> DENIED : "Timeout >= 10s OR ('#' & len < 4)"
    PIN_ENTRY --> VERIFY_LOCAL : "Key '#' & 4 <= len <= 6"

    VERIFY_LOCAL --> DENIED : "Hash Mismatch & fails < 3"
    VERIFY_LOCAL --> LOCKOUT : "Hash Mismatch & fails == 3 (tier++)"
    VERIFY_LOCAL --> UNLOCKED : "Hash Match & agent OFFLINE (base rules)"
    VERIFY_LOCAL --> AGENT_WAIT : "Hash Match & agent ONLINE (Send JSON dt)"

    AGENT_WAIT --> UNLOCKED : "ALLOW, or no answer in 1.5s, or agent drops"
    AGENT_WAIT --> OTP_ENTRY : "Agent cmd == OTP"
    AGENT_WAIT --> LOCKOUT : "Agent cmd == LOCKOUT (tier++, max(formula, sec))"

    OTP_ENTRY --> UNLOCKED : "Key '#' & OTP Match"
    OTP_ENTRY --> DENIED : "OTP Mismatch or Timeout >= 20s (fails < 3)"
    OTP_ENTRY --> LOCKOUT : "OTP Mismatch or Timeout (fails == 3, tier++)"

    UNLOCKED --> IDLE : "Elapsed >= 5s (Relay OFF)"
    DENIED --> IDLE : "Elapsed >= 1.8s"
    LOCKOUT --> IDLE : "Elapsed >= min(30 * 2^(tier-1), 900) s"

    IDLE --> SAFE_FAULT : "!eeprom_is_healthy()"
    PIN_ENTRY --> SAFE_FAULT : "!eeprom_is_healthy()"
    UNLOCKED --> SAFE_FAULT : "!eeprom_is_healthy() (Relay OFF)"
    SAFE_FAULT --> BOOT : "eeprom_probe_recovery() == true"

    IDLE --> EMERGENCY : "INT0 exit button (any state except BOOT)"
    LOCKOUT --> EMERGENCY : "INT0 exit button"
    EMERGENCY --> LOCKOUT : "10s elapsed & lockout_active == 1"
    EMERGENCY --> IDLE : "10s elapsed & lockout_active == 0"
```

**Güvenlik değişmezleri (FSM'nin garanti ettikleri):**
- **I1:** Röle yalnızca `UNLOCKED` veya `EMERGENCY` durumunda enerjilidir (`transition_to()` diğer tüm durumlarda röleyi kapatır).
- **I3:** `LOCKOUT` sırasında tuşlar atılır; hiçbir tuş girişi kapıyı açamaz.
- **I4:** `lockout_active` ve `lockout_tier` EEPROM'da tutulur; reset de acil çıkış butonu da kilidi iptal edemez.
- **I6:** AI ajanı kapıyı tek başına açamaz. PIN önce firmware tarafından doğrulanır; ajan yalnızca itiraz edebilir (OTP / LOCKOUT). Ajan çevrimdışıysa veya sessizse kilit temel kurallarla (yalnızca PIN) çalışmaya devam eder.

---

## 2. Matematiksel Güvenlik ve Kontrol Yasaları

### 2.1 Üstel Geri Çekilme (Exponential Back-Off)
Her 3 ardışık hatalı girişten (yanlış PIN, yanlış OTP veya süresi dolan OTP) sonra kilit seviyesi $k \in \{1, \dots, 6\}$ artırılır ve bekleme süresi:

$$T_{\text{lock}}(k) = \min\left(30 \cdot 2^{k - 1},\ 900\right)\text{ saniye}$$

(`Tier 1 = 30s`, `Tier 2 = 60s`, `Tier 3 = 120s`, `Tier 4 = 240s`, `Tier 5 = 480s`, `Tier 6+ = 900s` tavan). `lockout_active` bayrağı EEPROM'da tutulduğu için güç kesintisi (reset saldırısı) kilidi sıfırlayamaz. AI ajanı bir `LOCKOUT` isterse süre $\max(T_{\text{lock}}(k), \text{sec}_{\text{agent}})$ olur (yine 900 s ile sınırlı); yani ajan kilidi yalnızca uzatabilir, kısaltamaz.

### 2.2 Sabit Zamanlı Salted Hash (SHA-256)
PIN, 4 baytlık tuz ($S = \text{0x434D5045}$, big-endian) ile birleştirilip **SHA-256** (FIPS 180-4) ile özetlenir ve özetin ilk 16 baytı (128 bit) EEPROM'da saklanır:

$$H = \text{SHA-256}(S \,\|\, \text{PIN})[0..15]$$

SHA-256 harici kütüphane olmadan `security_hash.cpp` içinde yazılmıştır (sabit tablo AVR'de flash'ta / `PROGMEM`, 16 kelimelik kayan mesaj çizelgesi ile yalnızca ~64 bayt yığın). Doğrulama 16 baytın tamamını XOR'layıp OR'layan sabit zamanlı karşılaştırma ile yapılır (erken çıkış yok → zamanlama sızıntısı yok) ve düz metin PIN hash'lendikten hemen sonra bellekten silinir (`security_zero_memory`). Uygulama, `pc_fsm_sim.exe --selftest` ile standart NIST test vektörlerine karşı doğrulanır.

### 2.3 Tuş Ritmi Biyometrisi (Keystroke Dynamics — Bonus)
$L$ haneli PIN için $L-1$ adet tuşlar arası uçuş süresi ölçülür:

$$\Delta t_i = t_{\text{press}}(i) - t_{\text{press}}(i-1), \quad i \in \{1, \dots, L-1\}$$

Host AI Ajanı ortalama sapma Z-skoruna göre `ALLOW` (itiraz yok), dinamik `OTP` veya `LOCKOUT` kararı üretir. Ajan yalnızca PIN zaten doğrulandıktan sonra sorulur ve 1.5 s içinde yanıt vermezse PIN tek başına kapıyı açar:

$$Z(\mathbf{\Delta t}) = \frac{1}{L-1} \sum_{i=1}^{L-1} \frac{|\Delta t_i - \mu_i|}{\max(\sigma_i, \sigma_{\min})}$$

---

## 3. İşbirlikçi Süper Döngü Zamanlama Tablosu (`delay()` Yok)

| Görev | Periyot ($T_i$) | Tahmini WCET ($C_i$) | CPU Yükü |
|---|---|---|---|
| `keypad_scan_task` | `5 ms` | `~0.08 ms` | `%1.6` |
| `uart_poll_task` | `10 ms` | `~0.35 ms` | `%3.5` |
| `actuator_update_task` | `10 ms` | `~0.02 ms` | `%0.2` |
| `fsm_update_task` | `20 ms` | `~0.45 ms` | `%2.3` |
| `lcd_refresh_task` | `200 ms` | `~1.40 ms` | `%0.7` |
| `uart_send_heartbeat` | `1000 ms` | `~0.05 ms` (TX kuyruğuna yazma) | `<%0.1` |
| **Toplam** | — | **`~2.35 ms`** | **`~%8.4`** |

> Not: SHA-256 hesaplaması yalnızca `#` basıldığında (`VERIFY_LOCAL`) bir kez çalışır. Tüm pinler dolu olduğu için ayrı bir debug pini yoktur; süre `micros()` ile hash öncesi/sonrası ölçülüp UART'tan yazdırılarak rapora eklenmelidir. Watchdog süresinin çok altında kalmalıdır.
