# Student 2 (Burak) — Slide 3 Taslağı ve 70 Saniyelik Sunum/Savunma Rehberi

## 1. `draw.io` Diyagramını Rapora ve Slayta Aktarma (30 Saniye)
1. Tarayıcıdan **[app.diagrams.net](https://app.diagrams.net)** adresini aç.
2. **File → Open from → Device** menüsünden bu klasördeki `project8_tefsm_11states.drawio` dosyasını seç.
3. **File → Export as → PNG** (`Zoom: 300%`, `Transparent Background: Off`) veya **PDF** seçerek yüksek çözünürlüklü görseli indirip **Rapor Bölüm 4**'e ve **Slayt 3**'e yapıştır.

---

## 2. Slayt 3 İçeriği (Sunum PDF'i İçin Hazır Metin)

**Slide Title:** Timed Extended FSM Architecture, Security Math & Biometric Risk Model

- **Sol Taraf (%60 Alan):** `project8_tefsm_11states.drawio` görseli.
- **Sağ Taraf (%40 Alan — 4 Kısa Madde, Yazı Yığını Yok):**
  1. **Non-Blocking 6-Task Superloop (`0` `delay()`):**
     - `5 ms` keypad debounce, `10 ms` UART/actuators, `20 ms` Moore-output TEFSM, `200 ms` dirty-line LCD, `1 s` heartbeat + WDT refresh (`< 9%` CPU load).
  2. **Salted SHA-256 & Constant-Time Verification:**
     - $H = \text{SHA-256}(\text{Salt}_{32} \parallel \text{PIN})[0..15]$ in `PROGMEM`; branchless 16-byte XOR check + immediate SRAM zeroing.
  3. **Exponential Back-Off & Brute-Force Proof:**
     - $T_{\text{lock}}(k) = \min(30 \cdot 2^{k-1},\, 900)\text{ s}$, persisted in dual-CRC EEPROM.
     - 4-digit PIN crack time: **4.2 hours (no lock) $\rightarrow$ 17.5 days** (*6-digit: **4.8 years***).
  4. **Context-Aware Sentry Risk & EMA (+10% Bonus):**
     - $R = s(\mathbf{\Delta t}) + 0.5\cdot\text{fails} + 1.0\cdot\text{off\_hours}$ $\rightarrow$ `ALLOW` ($R<2$), `OTP` ($2\le R<4$), `LOCKOUT` ($R\ge 4$), $\alpha=0.1$ EMA adaptation.

---

## 3. Senin 70 Saniyelik Canlı Sunum Konuşman (Dakika `1:10 – 2:20`)

> *"Our controller is modeled as an 11-state Timed Extended Automaton with Moore-style relay outputs, running on a cooperative non-blocking superloop with zero `delay()` calls. Only `UNLOCKED` and `EMERGENCY` can energize the door relay, making safety invariants provable by inspection.*
>
> *When a user presses `#`, `VERIFY_LOCAL` computes a 128-bit salted SHA-256 digest in constant time and immediately wipes the plaintext PIN from SRAM. Three consecutive failures trigger exponential lockout, $T_{\text{lock}}(k) = \min(30 \cdot 2^{k-1}, 900)$ seconds—extending the average 4-digit brute-force search from 4.2 hours to 17.5 days, and persisting across power resets.*
>
> *[Canlı Demo — Proteus'ta 3 kez yanlış PIN girilir]* *As you see on the LCD right now, the 30-second lockout countdown runs while the 1-second UART heartbeat, `DUMP` command, and Watchdog continue completely unblocked. Finally, for the bonus Sentry layer, our `sentry_model.py` scores 5-millisecond keystroke intervals against an adaptive EMA profile to trigger dynamic OTP step-up challenges whenever typing rhythm deviates."*

---

## 4. Hoca Sana Soru Sorarsa (Muhtemel 4 Savunma Sorusu & Kısa Cevapların)

1. **"Neden Mealy yerine Moore-stili çıkış kullandınız?"**
   - *"Kapı rölesini geçişlere değil yalnızca aktif duruma (`UNLOCKED` / `EMERGENCY`) bağladık; böylece diğer 9 durumun tamamında rölenin kapalı kalacağı (`Invariant I1`) tek bir durum geçiş fonksiyonuyla kesin olarak garanti ediliyor."*
2. **"`millis()` sayacı taşarsa (overflow) zamanlayıcılar kilitlenir mi?"**
   - *"Hayır. Tüm kontroller işaretsiz 32-bit `uint32_t` ile `(now_ms - start_ms) >= period_ms` şeklinde yazıldı; modüler $2^{32}$ aritmetiği sayesinde 49.7. gündeki sıfırlanma geçişinde fark hesabı hatasız çalışmaya devam eder."*
3. **"Neden düz SHA-256 yerine Salt eklediniz ve neden sabit zamanlı karşılaştırma yaptınız?"**
   - *"32-bit salt, saldırgan EEPROM'u okusa bile tüm $10^4$ PIN için önceden hesaplanmış rainbow table kullanmasını engeller. Erken çıkan `memcmp` yerine 16 baytın tamamını XOR-OR ile tarayan sabit zamanlı kontrol ise osiloskopla kaç baytın eşleştiğinin ölçülmesini (timing side-channel) önler."*
4. **"Saldırgan Python ajanını hackleyip kapıyı açtırabilir mi veya sahte ritimle modeli bozabilir mi?"**
   - *"İkisi de imkânsız: Firmware PIN'i kendi içinde doğrulamadan ajana hiç sormaz; ajan yalnızca ek `OTP` veya daha uzun `LOCKOUT` isteyebilir (`Invariant I6`). Ayrıca EMA ($\alpha=0.1$) profil güncellemesi yalnızca doğrulanmış başarılı girişlerden sonra çalışır; yanlış PIN veya başarısız OTP denemeleri biyometrik profili asla zehirleyemez."*
