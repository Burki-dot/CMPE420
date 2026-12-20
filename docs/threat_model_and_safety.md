# Tehdit Modeli, Güvenlik Değişmezleri ve Hata Enjeksiyon Test Planı (Student 4 — Ata)

Bu doküman, teknik rapordaki **Bölüm 1 (Giriş ve Tehdit Modeli)** ve **Bölüm 7 (Güvenlik Değişmezleri ve Test Sonuçları — 15 Puan)** için güncel kaynak dokümandır (`newthings.md` ve `proteus/README.md` 16 Aralık güncellemeleriyle hizalanmıştır).

---

## 1. Tehdit Modeli (Threat Model)

Sistem fiziksel bir kapı kilidi denetleyicisi (`ATmega328P`) ve gözetleyici bir PC ajanından (`sentry_agent.py`) oluşur. Varsayılan saldırgan profili aşağıdaki vektörleri içerir:

| Tehdit ID | Saldırı / Hata Vektörü | Etki / Risk | Sistemdeki Savunma Mekanizması |
|---|---|---|---|
| **TH-1** | **Tuş Takımından Kaba Kuvvet (Brute Force)** | 4 haneli PIN ($10^4$ olasılık) kilitlemesiz ~4.17 saatte kırılabilir. | Her 3 hatada üstel kilitleme $T_{\text{lock}}(k) = \min(30 \cdot 2^{k-1}, 900)\text{ s}$ (ortalama kırılma süresi $\approx 17.5\text{ gün}$). |
| **TH-2** | **Omuz Sörfü / Ele Geçirilmiş PIN (Shoulder-Surfing)** | Saldırgan doğru PIN'i öğrenip girmeye çalışır veya bot/betik hızıyla enjekte eder. | Ajan `AUTH_REQ` içindeki 5 ms çözünürlüklü tuş ritmini ($\Delta t_i$) skorlar; $\Delta t_i < 45\text{ ms}$ ise anında `LOCKOUT`, $2 \le R < 4$ ise 4 haneli CSPRNG `OTP` ister. |
| **TH-3** | **Güç Kesme / Reset ile Kilit Sıfırlama** | Saldırgan `LOCKOUT` sırasında MCU'yu resetleyerek sayacı sıfırlamaya çalışır. | `fail_count`, `lockout_tier` ve `lockout_active` harici `24C04` EEPROM'da A/B çift kopya + CRC-8 ile saklanır; `BOOT` aktif kilidi kaldığı yerden başlatır. |
| **TH-4** | **EEPROM Dökümü / Zamanlama Yan Kanalı** | EEPROM okunarak PIN'e ulaşılması veya `memcmp` erken çıkış süresinin ölçülmesi. | Düz metin PIN hiç saklanmaz/gönderilmez; `SHA-256(Salt || PIN)[0..15]` ve 16 baytlık dallanmasız XOR-OR karşılaştırma (`security_hash.cpp`) + SRAM sıfırlama kullanılır. |
| **TH-5** | **I2C Veri Yolu Kesilmesi / EEPROM Kurcalama** | Harici `24C04` çıkarılırsa veya `SCL`/`SDA` kesilirse auth verisinin atlanması. | `0.5 s` periyodik ACK yoklaması + `Wire.setWireTimeout`; hata anında röle kapalı kilitlenir (`FSM_SAFE_FAULT`) ve denetim kayıtları dahili AVR EEPROM'a düşer. |
| **TH-6** | **UART Bozuk Paket / Çöp Veri / Ajan Çökmesi** | `COMPIM` hattına çöp byte basılması, ajanın çökmesi veya ajanın ele geçirilmesi. | `drivers_hw.cpp` 64 byte tampon sınırıyla bozuk satırları düşürür (`T12`). Ajan yalnızca sıkılaştırabilir (`OTP`/`LOCKOUT`); düşerse `3 s` içinde `AGENT_OFFLINE` olur ve temel PIN kuralları devam eder (`I6`). |
| **TH-7** | **Yazılım Kilitlenmesi / Acil Çıkış İhtiyacı** | Sonsuz döngüde rölenin açık kalması veya kilitli odada acil çıkış ihtiyacı. | `1 s` donanımsal Watchdog (`WDTO_1S`) + sürücüde `5.1 s` sert röle kesici (`I2`) + `D2 (INT0)` kesmesiyle kilidi iptal etmeden 10 s fail-safe çıkış (`FSM_EMERGENCY`). |

---

## 2. Güvenlik Değişmezleri (Safety Invariants `I1–I7`)

- **I1 (Moore Röle Kısıtı):** Kapı rölesi (`PIN_DOOR_RELAY`) **yalnızca** `FSM_UNLOCKED` veya `FSM_EMERGENCY` durumlarında `HIGH` olabilir; diğer 9 durumun tamamında `transition_to()` röleyi kapatır.
- **I2 (Sert Açık Kalma Süresi):** `FSM_UNLOCKED` en fazla `5.0 s` sürer. FSM takılsa bile `drivers_hw.cpp` içindeki bağımsız `actuator_update_task()` sayacı `5.1 s` (`RELAY_HARD_MAX_MS`) sonunda röleyi zorla keser.
- **I3 (Kilitte Tuş Yoksayma):** `FSM_LOCKOUT` durumunda `keypad_pop_key()` her 20 ms adımda kuyruğu boşaltır; hiçbir tuş girişi doğrulamaya veya kapı açılmasına yol açamaz.
- **I4 (Reset ve Acil Çıkış Karşısında Kilit Kalıcılığı):** `fail_count`, `lockout_tier` ve `lockout_active` `24C04` üzerinde çift kopya + CRC-8 ile saklanır. `RESET` butonu veya `D2 (INT0)` acil çıkışı aktif bir kilidi iptal edemez (`leave_emergency()` kilidi geri yükler).
- **I5 (Düz Metin PIN Gizliliği):** Düz metin PIN hiçbir zaman EEPROM'a yazılmaz ve UART'a basılmaz; `VERIFY_LOCAL` içinde özet alındıktan hemen sonra `security_zero_memory()` ile SRAM'den silinir.
- **I6 (Ajanın Tek Yönlü Yetkisi):** PIN doğrulaması her zaman AVR üzerindedir. Python ajanı kapıyı tek başına açamaz; yalnızca `OTP` veya mevcut formülden kısa olmayan `LOCKOUT` isteyebilir. *(Not: OTP kodu simülasyon kısayolu olarak UART üzerinden düz metin iletilir ve MCU üzerinde sabit zamanlı karşılaştırılır; savunmada belirtilir.)*
- **I7 (Kayıt Bütünlüğü ve Yıpranma Dengeleme):** Her güvenlik olayı (`GRANT`, `DENY`, `LOCKOUT`, `FAULT`, `BOOT`/`WDT_RESET`) 20 kayıtlık halka tampona 16-bit `seq` + `CRC-8` ile yazılır; `head` işaretçisi tutulmadığı için yazma ortasında güç kesilse bile bozuk kayıt CRC ile elenir.

---

## 3. Güncellenmiş Hata Enjeksiyon ve Doğrulama Test Planı (`T1–T14`)

> **Kapsam Notu (`newthings.md` & `proteus/README.md`):**
> - **T9 (Reed switch / Forced door)** kapsamdan çıkarılmıştır (paralel LCD + 4x3 keypad + INT0 exit tüm 20 Uno pinini kullandığından reed switch yoktur).
> - **A2 debug pini** çıkarılmıştır; röle açma süresi ve bobin sönümleme dalgası osiloskopla doğrudan `PIN_DOOR_RELAY` (`PB4`) ve `COIL_LOW` üzerinden ölçülür.
> - **T7** hata anahtarı Proteus şemasında **`I2C_CUT`** adıyla **`SCL` hattı** üzerindedir.

| ID | Senaryo / Enjekte Edilen Hata | Beklenen Sonuç | Değişmez | PC / Birim Test Durumu | Proteus Canlı Test Durumu |
|---|---|---|---|---|---|
| **T1** | Doğru PIN (`1234#`), ajan çevrimdışı veya `ALLOW` | Röle `5 s` açılır (`+4.41 V` bobin), sonra kapanır; `GRANT` loglanır | I1, I2, I7 | Geçti (`pc_fsm_sim` + `driver_test`) | **Geçti** (Proteus: `Enrollment 1/5–5/5`, `ALLOW`, LCD `ACCESS GRANTED`, `+4.41 V`, `mem=EXT`) |
| **T2** | 3 kez art arda yanlış PIN | `30 s` geri sayımlı `LOCKOUT`; tuşlar yoksayılır (**Canlı Demo**) | I3 | Geçti (`pc_fsm_sim`) | **Geçti** (Proteus: `LOCKED [Tier 1] Wait: 26s`, `0.00 V`, `LOCKOUT_SEC val=30`) |
| **T3** | T2 sonrası 3 kez daha yanlış PIN | `60 s` üstel kilitleme (Tier 2 doubling) | I3 | — (Kodda doğrulandı, Proteus'ta koşuldu) | **Geçti** (Proteus: `LOCKED [Tier 2] Wait: 57s`, `LOCKOUT_SEC val=60`) |
| **T4** | `LOCKOUT` sırasında `RESET` butonuna basma | Sistem yeniden başlar ve kalan kilit seviyesiyle `LOCKOUT` devam eder (**Canlı Demo**) | I4 | Geçti (`pc_fsm_sim` + `driver_test`) | **Geçti** (Proteus: `BOOT` sonrası `LOCKOUT_SEC val=30` ve `LOCKED [Tier 1] Wait: 28s`) |
| **T5** | 25 olay sonrası `sentry_agent.py` üzerinden `DUMP` gönderme | En yeni 20 kayıt, en eskiden en yeniye boşluksuz basılır | I7 | Geçti (`driver_test`) | **Geçti** (Proteus: Virtual Terminal + ajan konsolunda `#1 seq=28`..`#20 seq=47` tam döküm) |
| **T6** | Log yazımı ortasında yarım kalan kayıt (torn write) | Bozuk kayıt `[CRC ERR]` ile atlanır; son geçerli `seq`'ten devam eder | I7 | **Geçti** (`driver_test.exe` 47/47 içinde `-- Torn write` `[PASS]`) | Simülatörde doğrulandı (5 ms I2C yazma ortası simülasyonu) |
| **T7** | Proteus'ta `I2C_CUT` (SCL) anahtarını açma ve kapatma | Açılınca `FAULT: I2C/MEM` (`FSM_SAFE_FAULT`), röle kapalı, log dahili EEPROM'a geçer; kapanınca toparlanır (**Canlı Demo**) | I1 | Geçti (`pc_fsm_sim` + `driver_test`) | **Geçti** (Proteus: `I2C_CUT` açık → `FAULT: I2C/MEM`, `HW_FAULT_I2C`, `0.00 V`; kapalı → `EEPROM_RECOVERED` + `LOCKED / READY`) |
| **T8** | Bir tuşu `6 s` basılı tutma | Tek basım sayılır (tekrar etmez); `5 s` sonunda `KEY_STUCK` olayı gönderilir | — | Geçti (`driver_test`) | **Geçti** (Proteus: `evt=KEY_STUCK val=53`, bırakınca `KEY_RELEASED val=0`, tek basım) |
| ~~**T9**~~ | ~~Reed switch açılması~~ | **Çıkarıldı** (`newthings.md` Bölüm 0 — 20 pin dolu, BOM'da yok) | — | N/A | N/A |
| **T10** | `D2 (INT0)` acil çıkış butonuna basma | Anında `10 s` `EMERGENCY EXIT` açılışı, `EMERGENCY_EXIT` logu; aktif kilit varsa süre sonunda kilit devam eder | I1, I4 | Geçti (`pc_fsm_sim`) | **Geçti** (Proteus: `EMERGENCY EXIT / Door Open: 2s`, `+4.41 V`, sonra `LOCKOUT_SEC val=30` ile kilide dönüş) |
| **T11** | Debug `HANG` komutu (`while(1);`) | `WDTO_1S` (1 s) Watchdog MCU'yu sıfırlar; `MCUSR` `WDRF` okunur ve `WDT_RESET` loglanır | — | `safety.cpp` + `HANG` + `EVT_WDT_RESET` eklendi | **Geçti** (Proteus, 18 Aralık, `PROTEUS_WDT_DEMO 1` hex: `HANG` sonrası Simulation Log "[AVR WATCHDOG] Timer expired", yeni `BOOT`, `WDT_RESET`; `DUMP` `BOOT` → `WDT_RESET` ile bitiyor. Görseller: `docs/figures/t11/`) |
| **T12** | UART üzerinden 200 çöp byte / aşırı uzun satır gönderme | Parser satırı düşürür; MCU çökmez, taşma olmaz, sonraki `STATUS` yanıt verir | — | **Geçti** (`driver_test.exe` `[PASS] 200 junk bytes are dropped; STATUS still answers`) | Simülatörde doğrulandı |
| **T13** | Doğru PIN + düzensiz tuş ritmi (ajan `CNCB0` bağlı) | Ajan `R` skoruna göre `OTP` yollar; doğru OTP açar, yanlış OTP `fail_count++` sayar (**Canlı Demo**) | I6 | Geçti (`sentry_model.py` + `sentry_agent.py` + `pc_fsm_sim`) | **Geçti** (Proteus: `CADENCE ALERT!`, `OTP_FAIL` → kilitlemedi, doğru OTP `1245#` → `OTP_PASS` + `ACCESS GRANTED` + `+4.41 V`) |
| **T14** | Python ajanını kapatma (`Ctrl+C`) | `3 s` içinde `AGENT_OFFLINE` loglanır; doğru PIN kapıyı temel kurallarla açmaya devam eder (**Canlı Demo**) | I6 | Geçti (`pc_fsm_sim`) | **Geçti** (Proteus: `Ctrl+C` → Virtual Terminal `AGENT_OFFLINE`, ardından `1234#` ile `ACCESS GRANTED` + `+4.41 V`) |

> **Ek Bellek/Stack Doğrulaması (`STATUS`):** Proteus üzerinde tüm senaryolar (PIN doğrulama, OTP, lockout, I2C recovery, DUMP) koşturulduktan sonra gönderilen `STATUS` komutu `stack_min_free = 927 B` döndürmüştür (`1292 B` boş RAM içinde tepe stack kullanımı `365 B`, taşma riski yok).
