# Formal Timed Extended FSM (TEFSM) & Matematiksel Modelleme (Student 2 — Burak)

Bu doküman, teknik rapordaki **Bölüm 4 (FSM Diyagramı, Geçiş Tablosu, Matematiksel Modeller, Zamanlama Bütçesi — 20 Puan)** ve **Bölüm 6 (Otonom Ajan Risk & EMA Adaptasyon Modeli — +10 Bonus)** için doğrudan referans kaynağıdır.

---

## 1. Formal Durum Geçiş Diyagramı (11 Durumlu Timed Extended Automaton)

Sistem $\mathcal{M} = (S, s_0, V, \Sigma, G, \delta)$ olarak tanımlanmış **Moore-stili çıkışlı** bir **Timed Extended Automaton** mimarisindedir: kapı rölesi yalnızca aktif duruma (`UNLOCKED` veya `EMERGENCY`) bağlıdır; bu sayede güvenlik değişmezleri (safety invariants) durum uzayı üzerinde doğrudan ispatlanabilir.

```mermaid
stateDiagram-v2
    [*] --> BOOT
    BOOT --> LOCKOUT : "lockout_active == 1 (Anti-Reset)"
    BOOT --> IDLE : "EEPROM OK & lockout_active == 0"
    BOOT --> SAFE_FAULT : "EEPROM / I2C Error"

    IDLE --> PIN_ENTRY : "Digit [0-9] (len=1, t0=press_ms)"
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

### Formal Durum Geçiş Tablosu

| Kaynak Durum | Olay / Guard (Koruma Koşulu) | Hedef Durum | Eylem |
|---|---|---|---|
| `BOOT` | EEPROM magic + A/B CRC geçerli, `lockout_active == 0` | `IDLE` | Hash & sayaçları yükle, `BOOT` (ve `WDRF` varsa `WDT_RESET`) logla |
| `BOOT` | EEPROM geçerli, `lockout_active == 1` | `LOCKOUT` | Kalan kilit seviyesini ($k$) yeniden başlat |
| `BOOT` | I2C NACK veya her iki kopya bozuk | `SAFE_FAULT` | Röle OFF, dahili EEPROM'a hata logla |
| `IDLE` | Rakam `[0-9]` | `PIN_ENTRY` | `pin_buf[0] = key`, `last_key_ms = press_ms` (`5 ms` çözünürlük) |
| `PIN_ENTRY` | Rakam `[0-9]` $\land$ `pin_len < 6` | `PIN_ENTRY` | $\Delta t_i = t_{\text{press}} - t_{\text{last}}$ kaydet, LCD `****` maskele |
| `PIN_ENTRY` | `*` tuşu | `IDLE` | `pin_buf` ve `dt_ms` RAM temizle |
| `PIN_ENTRY` | $t_{\text{now}} - t_{\text{last}} \ge 10\text{ s}$ veya (`#` $\land$ `pin_len < 4`) | `DENIED` | Tamponları sıfırla, uyarı göster |
| `PIN_ENTRY` | `#` tuşu $\land$ $4 \le \text{pin\_len} \le 6$ | `VERIFY_LOCAL` | Doğrulamayı tetikle |
| `VERIFY_LOCAL` | SHA-256 eşleşmedi $\land$ `fail_count + 1 < 3` | `DENIED` | `fail_count++` kaydet, `PIN_WRONG` logla |
| `VERIFY_LOCAL` | SHA-256 eşleşmedi $\land$ `fail_count + 1 == 3` | `LOCKOUT` | `tier++`, `lockout_active = 1` kaydet, `LOCKOUT_START` logla |
| `VERIFY_LOCAL` | SHA-256 eşleşti $\land$ `!agent_online` | `UNLOCKED` | Temel kurallar: `fail_count = 0`, `tier = 0`, 5 sn röle aç |
| `VERIFY_LOCAL` | SHA-256 eşleşti $\land$ `agent_online` | `AGENT_WAIT` | `AUTH_REQ` ($\mathbf{\Delta t}$ dizisi, rakamsız) gönder |
| `AGENT_WAIT` | `ALLOW` veya `1.5 s` sessizlik veya ajan düştü | `UNLOCKED` | İtiraz yok → kapıyı 5 sn aç |
| `AGENT_WAIT` | `OTP` komutu geldi | `OTP_ENTRY` | 4 haneli beklenen OTP'yi sakla, `OTP_CHALLENGE` logla |
| `AGENT_WAIT` | `LOCKOUT` komutu geldi | `LOCKOUT` | `tier++`, $\max(T_{\text{lock}}(k), \text{sec})$ uygula ($\le 900\text{ s}$) |
| `OTP_ENTRY` | `#` $\land$ sabit zamanlı OTP eşleşti | `UNLOCKED` | `OTP_GRANTED` logla, sayaçları sıfırla, 5 sn röle aç |
| `OTP_ENTRY` | Yanlış OTP veya $20\text{ s}$ zaman aşımı | `DENIED` / `LOCKOUT` | 1 başarısız deneme sayılır (`3` olursa `LOCKOUT`) |
| `UNLOCKED` | $t_{\text{now}} - t_{\text{enter}} \ge 5\text{ s}$ | `IDLE` | Röle OFF (ayrıca sürücüde `5.1 s` donanımsal kesici) |
| `LOCKOUT` | $t_{\text{now}} - t_{\text{enter}} \ge T_{\text{lock}}(k)$ | `IDLE` | Tuşlar yok sayılır; süre bitince `lockout_active = 0` |
| Herhangi (`!= BOOT`) | `D2 (INT0)` acil çıkış butonu | `EMERGENCY` | 10 sn röle ON (`EMERGENCY_EXIT`); bitince aktif kilit varsa `LOCKOUT`'a dön |
| Herhangi (`!= BOOT, EMERGENCY`) | `!eeprom_is_healthy()` | `SAFE_FAULT` | Röle OFF; `1 s` aralıkla kurtarma yoklaması yap |

**FSM Tarafından Garanti Edilen Güvenlik Değişmezleri (Invariants):**
- **I1:** Röle yalnızca `UNLOCKED` veya `EMERGENCY` durumlarında enerjilidir.
- **I2:** `UNLOCKED` en fazla `5 s` sürer (`drivers_hw.cpp` içinde FSM'den bağımsız `5.1 s` sert kesici vardır).
- **I3:** `LOCKOUT` sırasında tuş kuyruğu sürekli boşaltılır; hiçbir tuş kapıyı açamaz.
- **I4:** `lockout_active` ve `lockout_tier` EEPROM'da A/B çift kopya + CRC-8 ile saklanır; ne reset ne de acil çıkış butonu aktif kilidi iptal edebilir.
- **I5:** Düz metin PIN hiçbir zaman EEPROM'a yazılmaz veya UART'tan gönderilmez; özet alındıktan hemen sonra SRAM'den silinir.
- **I6:** AI ajanı kapıyı tek başına açamaz; yalnızca doğrulanmış PIN sonrasında erişimi sıkılaştırabilir (`OTP` / `LOCKOUT`).

---

## 2. Rapordaki 6 Matematiksel Model

### 2.1 Üstel Geri Çekilme (Exponential Back-Off) Yasası
Son başarılı girişten bu yana gerçekleşen her 3 hatalı deneme serisinde kilit seviyesi $k \in \{1, 2, \dots, 6\}$ bir artırılır:

$$T_{\text{lock}}(k) = \min\left(30 \cdot 2^{k - 1},\ 900\right)\text{ s}$$

(`k=1: 30s`, `k=2: 60s`, `k=3: 120s`, `k=4: 240s`, `k=5: 480s`, `k>=6: 900s` tavan). Ajan kaynaklı kilitlerde süre $\min(\max(T_{\text{lock}}(k), \text{sec}_{\text{agent}}), 900)$ olarak sınırlandırılır.

### 2.2 Kaba Kuvvet (Brute-Force) Saldırı Dayanımı Analizi
$N = 10^4$ kombinasyonlu 4 haneli PIN için rastgele aramada ortalama deneme sayısı $N / 2 = 5\,000$'dir (tuşlama süresi $\approx 3\text{ s}$/deneme):
- **Kilitlemesiz sistem:** $5\,000 \times 3\text{ s} = 15\,000\text{ s} \approx \mathbf{4.17\text{ saat}}$.
- **Üstel kilitlemeli sistemimiz:** $5\,000 / 3 \approx 1\,666$ kilit döngüsü oluşur. İlk 5 kilit toplam $30 + 60 + 120 + 240 + 480 = 930\text{ s}$ sürer; kalan $1\,661$ döngü $900\text{ s}$ tavanına çarpar:

$$T_{\text{attack, 4-digit}} \approx 15\,000 + 930 + 1\,661 \times 900 = 1\,510\,830\text{ s} \approx \mathbf{17.5\text{ gün}}$$

- **6 haneli PIN ($N = 10^6$) kullanıldığında:** Ortalama $500\,000$ deneme ($\approx 166\,666$ kilit döngüsü) ile beklenen kırılma süresi $T_{\text{attack, 6-digit}} \approx 1.51 \times 10^8\text{ s} \approx \mathbf{4.79\text{ yıl}}$ seviyesine çıkar.

### 2.3 Fiziksel Eyleyici (Plant) Modeli: Kapı Kilit Rölesi RL Devresi
Kapı kilit selenoidi / röle bobini seri endüktans ($L$) ve iç dirençten ($R$) oluşan birinci dereceden sürekli-zamanlı bir RL devresidir:

$$L \frac{di(t)}{dt} + R\,i(t) = V_{cc} \cdot u(t) \implies i(t) = \frac{V_{cc}}{R}\left(1 - e^{-t/\tau}\right), \quad \tau = \frac{L}{R}$$

`BC547` sürücü transistörü kesime gittiğinde ($di/dt < 0$), bobin üzerinde oluşan ters EMK darbesi ($v_L = L \frac{di}{dt}$) paralel bağlı `1N4007` flyback diyotu tarafından $V_{cc} + 0.7\text{ V}$ seviyesinde kırpılarak transistörün delinmesi önlenir (Proteus osiloskop grafiğinde diyotlu/diyotsuz olarak doğrulanır).

### 2.4 EEPROM Ring Buffer Aşınma Dengeleme (Wear-Leveling) Ömür Analizi
Denetim kayıtları ayrı bir `head` işaretçisi yazılmadan (sıra numarası `seq` taramasıyla) $M = 20$ hücreye eşit dağıtılır. Hücre başına yazma ömrü $E$ ve günlük olay sayısı $e = 200\text{ olay/gün}$ için beklenen bellek ömrü:

$$\text{Lifetime}_{\text{days}} = \frac{E \cdot M}{e}$$

- **AVR Dahili EEPROM ($E = 10^5$ döngü):** $\frac{10^5 \times 20}{200} = 10\,000\text{ gün} \approx \mathbf{27.4\text{ yıl}}$.
- **Harici 24C04 I2C EEPROM ($E = 10^6$ döngü):** $\frac{10^6 \times 20}{200} = 100\,000\text{ gün} \approx \mathbf{273.9\text{ yıl}}$.

### 2.5 Kriptografik Salted SHA-256 ve Sabit Zamanlı Karşılaştırma
4 baytlık büyük-uçlu (big-endian) tuz ($S = \text{0x434D5045}$) ve PIN rakamları birleştirilerek FIPS 180-4 **SHA-256** ile özetlenir; özetin ilk 16 baytı (128 bit) saklanır:

$$H = \text{SHA-256}(S \,\|\, \text{PIN})[0..15]$$

Sabit tablo `PROGMEM` (flash) içindedir ve 16 kelimelik kayan mesaj çizelgesiyle SRAM yığın kullanımı `~64 bayt` ile sınırlandırılmıştır. Karşılaştırma 16 baytın tamamı üzerinde dallanmasız XOR-OR biriktiricisiyle sabit zamanda yapılır:

$$\Delta = \big\|_{i=0}^{15} \left(H_{\text{candidate}}[i] \oplus H_{\text{stored}}[i]\right), \quad \text{Match} \iff (\Delta == 0)$$

### 2.6 Otonom Ajan: Biyometrik Ritim, Bağlamsal Risk ve EMA Adaptasyonu (`sentry_model.py`)
$L$ haneli PIN girişi için $n = L - 1$ adet uçuş süresi $\Delta t_i = t_{\text{press}}(i) - t_{\text{press}}(i-1)$ (`5 ms` çözünürlüklü) ölçülür. İlk 5 gerçek girişte $(\mu_i, \sigma_i)$ profili çıkarıldıktan sonra anomali skoru $s$ ve bağlamsal risk skoru $R$ hesaplanır:

$$s(\mathbf{\Delta t}) = \frac{1}{n} \sum_{i=1}^{n} \frac{|\Delta t_i - \mu_i|}{\max(\sigma_i,\ 25\text{ ms})}$$

$$R = w_1 \cdot s + w_2 \cdot \text{recent\_fails} + w_3 \cdot \text{off\_hours}, \quad (w_1 = 1.0,\; w_2 = 0.5,\; w_3 = 1.0)$$

- $R < 2.0 \implies$ `ALLOW` ve Üstel Hareketli Ortalama (**EMA**, $\alpha = 0.1$) ile profil adaptasyonu:
  $$\mu_i^{(t+1)} = (1 - \alpha)\mu_i^{(t)} + \alpha \Delta t_i, \qquad \sigma_i^{(t+1)} = \max\left(25,\ (1 - \alpha)\sigma_i^{(t)} + \alpha |\Delta t_i - \mu_i^{(t)}|\right)$$
- $2.0 \le R < 4.0 \implies$ `OTP` (4 haneli CSPRNG doğrulama kodu; OTP geçilmeden profil güncellenmez, zehirlenme önlenir).
- $R \ge 4.0$ veya $\exists i:\; \Delta t_i < 45\text{ ms}$ (bot hızı) $\implies$ `LOCKOUT` (adaptif süre artırımı).

---

## 3. İşbirlikçi Süper Döngü Zamanlama Bütçesi ve `millis()` Taşma İspatı

| Görev | Periyot ($T_i$) | Tahmini WCET ($C_i$) | CPU Yükü |
|---|---|---|---|
| `keypad_scan_task` | `5 ms` | `~0.08 ms` | `%1.6` |
| `uart_poll_task` | `10 ms` | `~0.35 ms` | `%3.5` |
| `actuator_update_task` | `10 ms` | `~0.02 ms` | `%0.2` |
| `fsm_update_task` | `20 ms` | `~0.45 ms` (`VERIFY_LOCAL` SHA-256 anında `~1.5 ms`) | `%2.3` |
| `lcd_refresh_task` | `200 ms` | `~1.40 ms` (yalnızca satır değiştiğinde) | `%0.7` |
| `uart_send_heartbeat` | `1000 ms` | `~0.05 ms` | `<%0.1` |
| **Toplam Süper Döngü** | — | **Normal tur `~2.35 ms` / Tepe `< 4 ms`** | **`~%8.4` (`1.0 s` `WDTO_1S` sınırının `>250x` altında)** |

> **Bellek ve Zamanlama Kanıtı (18 Aralık Proteus Koşusu):** Tüm sabit metinler `FS("...")` ile Flash'ta tutulduğu için toplam statik SRAM tüketimi **`756 / 2048 B (%36)`** seviyesindedir (`STATUS` çıktısında `stack_min_free = 927 B`, tepe stack `365 B`). Tüm 20 pin dolu olduğundan (`A2` debug pini yoktur) zamanlama doğrulaması doğrudan röle osiloskop izi (`PB4` + `COIL_LOW`, `5.0 s` darbe) ve Logic Analyzer (`SDA/SCL` + `MCU_TX`) ile yapılır.

**`millis()` 49.7 Gün Taşma (Wrap-Around) Güvenliği (Savunma Sorusu):**
Tüm zamanlayıcı kontrolleri işaretsiz 32-bit (`uint32_t`) çıkarma aritmetiği `(now_ms - start_ms) >= period_ms` biçiminde yazılmıştır. Modüler $2^{32}$ aritmetiğinde $t_{\text{now}}$ sayacı `0xFFFFFFFF` $\to$ `0x00000000` noktasından taşsa bile $(t_{\text{now}} - t_{\text{start}}) \bmod 2^{32}$ farkı gerçek geçen milisaniyeyi hatasız verir ($T < 2^{31}\text{ ms} \approx 24.8\text{ gün}$ olduğu sürece hiçbir zamanlayıcı kilitlenmez).
