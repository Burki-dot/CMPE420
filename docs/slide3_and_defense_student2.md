# Student 2 (Burak) — Slide 3 Taslağı ve 70 Saniyelik Sunum/Savunma Rehberi

_(18 Aralık 2026 dondurulmuş firmware, `%36` SRAM ölçümü ve canlı Proteus oturumuyla güncellendi)_

## 1. FSM Diyagramını Rapora ve Slayta Ekleme (Hazır Dosyalar)
- **Seçenek A (Hemen Sürükle-Bırak — Sıfır Ek İşlem):** Bu klasördeki vektörel **`tefsm_11states_diagram.svg`** dosyasını doğrudan PowerPoint / Google Slides / Word / Canva içine sürükleyip bırakabilirsin (sonsuz çözünürlüklüdür, bulanıklaşmaz).
- **Seçenek B (`draw.io` ile Düzenleme / PNG Çıktısı):** Tarayıcıdan **[app.diagrams.net](https://app.diagrams.net)** aç → **File → Open from → Device** → `project8_tefsm_11states.drawio` seç → **File → Export as → PNG (`300%`) / PDF**.

---

## 2. Slayt 3 İçeriği (5 Slaytlık Ortak Sunumun 3. Slaytı)

**Slide Title:** 11-State Moore TEFSM, Security Math & Biometric Risk Model

- **Sol Taraf (%60 Alan):** `tefsm_11states_diagram.svg` (veya `.drawio` PNG çıktısı).
- **Sağ Taraf (%40 Alan — 4 Özlü Madde):**
  1. **Non-Blocking 6-Task Superloop (`0` `delay()`, `36%` SRAM):**
     - `5 ms` keypad, `10 ms` UART/actuators, `20 ms` Moore TEFSM, `200 ms` dirty-line LCD, `1 s` HB + `1 s` WDT (`756 B` static RAM, `927 B` min free stack, `< 4 ms` peak pass).
  2. **Salted SHA-256 & Constant-Time Verification:**
     - $H = \text{SHA-256}(\text{0x434D5045} \parallel \text{PIN})[0..15]$ in `PROGMEM`; 16-byte XOR-OR check + immediate SRAM scrubbing (`I5`).
  3. **Exponential Back-Off & Brute-Force Resistance:**
     - $T_{\text{lock}}(k) = \min(30 \cdot 2^{k-1},\, 900)\text{ s}$, persisted in dual-CRC `24C04` (`I4`).
     - Average 4-digit search: **4.17 hours (no lock) $\rightarrow$ 17.5 days** (*6-digit: **4.79 years***).
  4. **Context-Aware Sentry Risk & EMA (+10% Bonus):**
     - 5-sample enrollment; $R = s(\mathbf{\Delta t}) + 0.5\cdot\text{fails} + 1.0\cdot\text{off\_hours}$ $\rightarrow$ `ALLOW` ($R<2$), 4-digit `OTP` ($2\le R<4$), `LOCKOUT` ($R\ge 4$ or $\Delta t < 45\text{ ms}$), $\alpha=0.10$ EMA adaptation.

---

## 3. Senin 70 Saniyelik Canlı Sunum Konuşman (Dakika `1:10 – 2:20`)

> *"Our controller is an 11-state Timed Extended Automaton with Moore-style relay outputs running on a 6-task non-blocking superloop with zero `delay()` calls and only 36% SRAM footprint. Only `UNLOCKED` and `EMERGENCY` can energize the relay, enforcing safety invariant I1 by construction.*
>
> *On pressing `#`, `VERIFY_LOCAL` computes a 128-bit salted SHA-256 digest in constant time and immediately scrubs the plaintext PIN from SRAM. Three consecutive failures trigger exponential lockout, $T_{\text{lock}}(k) = \min(30 \cdot 2^{k-1}, 900)$ seconds—raising expected 4-digit brute-force time from 4.2 hours to 17.5 days, persisted in dual-CRC EEPROM across resets.*
>
> *[Canlı Demo — Proteus'ta 3 kez yanlış PIN girilir]* *As you see on the LCD, the 3rd wrong PIN enters the 30-second lockout countdown directly, while our 1-second UART heartbeat and `DUMP` commands continue completely unblocked. For the +10 bonus, `sentry_model.py` scores 5-millisecond keystroke intervals against a 5-sample EMA-adapted profile to issue dynamic OTP step-up challenges on anomalous typing rhythms."*

*(Not: Proteus tüm sanal ölçüm aletleri açıkken gerçek zamanın `1/3 – 1/7` hızında çalıştığından 30 sn'lik geri sayımın bitmesini kürsüde bekleme; geri sayım akarken konuşmanı bitirip sözü doğrudan Ada'nın `DUMP` gösterimine devret!)*

---

## 4. Bireysel Teknik Savunma — Hocanın Sana Sorabileceği 6 Soru ve Cevapları

1. **"Moore mu Mealy mi kullandınız, neden?"**
   - *"Moore-stili çıkışlı Extended FSM kullandık: kapı rölesi geçişlere değil yalnızca aktif duruma (`UNLOCKED` veya `EMERGENCY`) bağlıdır. `transition_to()` diğer 9 durumun tamamında röleyi kapattığı için `Invariant I1` tek noktadan kesin olarak ispatlanır."*
2. **"`millis()` sayacı 49.7 gün sonra taşarsa (overflow) zamanlayıcılar bozulur mu?"**
   - *"Bozulmaz. Tüm zaman kontrolleri işaretsiz 32-bit `uint32_t` ile `(now_ms - start_ms) >= period_ms` şeklinde yazıldı; modüler $2^{32}$ aritmetiği sayesinde taşma anında da fark hesabı tam doğru sonucu verir."*
3. **"Neden PIN'e Salt eklediniz ve neden sabit zamanlı karşılaştırma yaptınız?"**
   - *"32-bit salt, EEPROM okunsa bile $10^4$ PIN için hazır rainbow table kullanılmasını engeller. Erken çıkan `memcmp` yerine 16 baytın tamamını XOR-OR biriktiricisiyle taramak ise kaç baytın eşleştiğinin zamanlama farkından anlaşılmasını (timing side-channel) önler."*
4. **"3. yanlış PIN'de neden 'Attempt 3 of 3' yazmıyor ve reset / I2C hatası sonrası kilit neden kalan saniyeden değil tam 30 saniyeden başlıyor?"** *(Ada'nın Proteus notu)*
   - *"3. hata doğrudan `LOCKOUT` geçiş koşulunu (`fail_count == 3`) sağladığı için gecikmesiz kilit ekranına girer. Kalan saniyeyi her saniye EEPROM'a yazmak bellek hücresini hızla aşındıracağı için yalnızca `lockout_active = 1` ve `tier` saklanır; reset veya I2C kurtarması sonrası tam kademe süresinden başlamak hem EEPROM ömrünü (274 yıl) korur hem de kilidin asla kısalmamasını (`Invariant I4`) garanti eder."*
5. **"Python ajanı hacklenirse kapıyı açabilir mi veya yanlış denemeler biyometrik profili bozar mı?"**
   - *"Hayır. PIN her zaman önce AVR üzerinde doğrulanır; ajan kapıyı tek başına açamaz, yalnızca ek `OTP` veya mevcut formülden kısa olmayan `LOCKOUT` isteyebilir (`Invariant I6`). Ayrıca EMA ($\alpha=0.10$) güncellemesi yalnızca doğrulanmış başarılı girişlerden sonra çalışır; yanlış PIN veya başarısız OTP profili asla güncellemez."*
6. **"ATmega328P'de SHA-256 ve 11 durumlu FSM nasıl %36 SRAM'e sığdı?"**
   - *"SHA-256 yuvarlama sabitlerini `PROGMEM`'de tuttuk ve 64 kelimelik dizi yerine 16 kelimelik kayan mesaj çizelgesi (`64 B` stack) kullandık. Tüm sabit LCD/JSON metinleri de `FS()` ile Flash'ta tutulduğu için statik RAM `756 B (%36)` kaldı ve Proteus `STATUS` testinde `927 B` boş stack doğrulandı."*
