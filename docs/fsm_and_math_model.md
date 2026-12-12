# Formal Timed Extended FSM (TEFSM) & Matematiksel Modelleme (Student 2)

Bu doküman, teknik rapordaki **1. Kategori: Theoretical Modeling & FSM Design (20 Puan)** ve **3. Kategori: Embedded Code Architecture (25 Puan)** bölümlerinin referans kaynağıdır.

---

## 1. Formal Durum Geçiş Diyagramı

Sistem $\mathcal{M} = (S, s_0, V, \Sigma, G, \delta)$ olarak tanımlanmış **10 durumlu bir Timed Extended Automaton** mimarisindedir.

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
    VERIFY_LOCAL --> AGENT_WAIT : "Hash Match (Send JSON dt)"

    AGENT_WAIT --> UNLOCKED : "Agent cmd == GRANT"
    AGENT_WAIT --> OTP_ENTRY : "Agent cmd == OTP"
    AGENT_WAIT --> LOCKOUT : "Agent cmd == LOCKOUT"
    AGENT_WAIT --> DENIED : "Timeout >= 2.5s (Fail-Closed)"

    OTP_ENTRY --> UNLOCKED : "Key '#' & OTP Match"
    OTP_ENTRY --> LOCKOUT : "Key '#' & OTP Mismatch (tier++)"
    OTP_ENTRY --> DENIED : "Timeout >= 20s"

    UNLOCKED --> IDLE : "Elapsed >= 5s (Relay OFF)"
    DENIED --> IDLE : "Elapsed >= 1.8s"
    LOCKOUT --> IDLE : "Elapsed >= 30 * 2^(tier-1) s"

    IDLE --> SAFE_FAULT : "!eeprom_is_healthy()"
    PIN_ENTRY --> SAFE_FAULT : "!eeprom_is_healthy()"
    UNLOCKED --> SAFE_FAULT : "!eeprom_is_healthy() (Relay OFF)"
    SAFE_FAULT --> BOOT : "eeprom_probe_recovery() == true"
```

---

## 2. Matematiksel Güvenlik ve Kontrol Yasaları

### 2.1 Üstel Geri Çekilme (Exponential Back-Off)
Her 3 ardışık hatalı girişten sonra kilit seviyesi $k \in \{1, \dots, 6\}$ artırılır ve bekleme süresi:

$$T_{\text{lock}}(k) = 30 \cdot 2^{\min(k, 6) - 1}\text{ saniye}$$

(`Tier 1 = 30s`, `Tier 2 = 60s`, `Tier 3 = 120s`, `Tier 4 = 240s`, `Tier 5 = 480s`, `Tier 6 = 960s`). `lockout_active` bayrağı EEPROM'da tutulduğu için güç kesintisi (reset saldırısı) kilidi sıfırlayamaz.

### 2.2 Sabit Zamanlı Salted Hash
32-bit tuz ($S = \text{0x434D5045}$) ile FNV-1a + Murmur3 çığ karıştırıcısı kullanılır; doğrulama sabit zamanlı bit düzeyinde XOR (`diff = hash_a ^ hash_b`) ile çalışır ve karşılaştırma sonrası düz metin PIN bellekten anında temizlenir (`security_zero_memory`).

### 2.3 Tuş Ritmi Biyometrisi (Keystroke Dynamics — Bonus)
$L$ haneli PIN için $L-1$ adet tuşlar arası uçuş süresi ölçülür:

$$\Delta t_i = t_{\text{press}}(i) - t_{\text{press}}(i-1), \quad i \in \{1, \dots, L-1\}$$

Host AI Ajanı ortalama sapma Z-skoruna göre `GRANT`, dinamik `OTP` veya `LOCKOUT` kararı üretir:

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
| **Toplam** | — | **`~2.30 ms`** | **`~%8.3`** |
