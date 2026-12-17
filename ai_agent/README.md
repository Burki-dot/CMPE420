# Context-Aware Sentry AI Agent (`ai_agent/`)

- **Biyometrik Risk & EMA Adaptasyon Modeli (`sentry_model.py`):** Burak (Student 2) — **Hazır & Test Edildi**
- **Seri Port Köprüsü & Konsol/CSV Ajanı (`sentry_agent.py`):** Ata (Student 4)

---

## 1. AVR Firmware (`drivers_hw.cpp`) ile Güncel JSON Sözleşmesi (`9600 baud, 8N1`)

> **Önemli Sınır (`drivers_hw.cpp`):** Bilgisayardan AVR'ye gönderilen her satır **`\n` ile bitmeli** ve **63 karakterden kısa** olmalıdır (`sentry_model.py` içindeki `format_avr_command()` bunu otomatik garanti eder).

### AVR'den Bilgisayara Gelen Satırlar (TX)
1. **Kalp Atışı (Her `1 s`):**
   ```json
   {"type":"HB","st":"IDLE","tier":0}
   ```
   - Ajan her `HB` satırına hemen `{"cmd":"ACK"}\n` yanıtı dönmelidir. `3 saniye` boyunca hiçbir satır gelmezse AVR ajanı **çevrimdışı (`AGENT_OFFLINE`)** işaretler ve temel PIN + Lockout kurallarıyla tek başına çalışmaya devam eder (graceful degradation).
2. **Biyometrik Doğrulama İsteği (Yalnızca PIN doğruysa ve ajan çevrimiçiyse):**
   ```json
   {"type":"AUTH_REQ","len":4,"fails":0,"tier":0,"dt":[185,210,192]}
   ```
   - `dt`: Tuşlar arası milisaniye geçiş süreleri ($\Delta t_1, \dots, \Delta t_{L-1}$), `5 ms` çözünürlüklü. Rakamlar asla gönderilmez.
   - **Karar Penceresi:** Ajan **`1.5 saniye` (`1500 ms`)** içinde yanıt dönmelidir; sessiz kalırsa doğru PIN tek başına kapıyı açar.
3. **Olay ve Denetim Kayıt Bildirimleri:**
   ```json
   {"type":"EVENT","evt":"OTP_GRANTED","val":1}
   {"type":"LOG","seq":12,"t":145,"evt":"GRANT","det":4,"mem":"EXT"}
   ```

### Bilgisayardan AVR'ye Gönderilen Komutlar (RX)
- **Kalp Atışı Yanıtı (karar değildir, bağlantıyı canlı tutar):** `{"cmd":"ACK"}\n`
- **Normal Ritim ($R < 2.0$ — İtiraz Yok):** `{"cmd":"ALLOW"}\n`
- **Şüpheli Ritim ($2.0 \le R < 4.0$ — 4 Haneli Dinamik OTP İste):** `{"cmd":"OTP","code":"4829"}\n`
- **Saldırı / Bot Hızı ($R \ge 4.0$ veya $\Delta t_i < 45\text{ ms}$):** `{"cmd":"LOCKOUT","sec":120}\n` *(Firmware `max(formül, sec)` uygular ve `900 s` ile sınırlar; ajan kilidi kısaltamaz — Invariant I6).*
- **Denetim Kayıtlarını veya Durumu İste:** `DUMP\n` veya `STATUS\n` (`STATUS` yanıtında 17 Aralık'tan beri ek bir `stack_min_free` alanı var. Ajan bilmediği alanları yok saydığı için değişiklik gerekmez.)
- **T11 (Watchdog):** `HANG\n` gönderin. Firmware 17 Aralık'tan beri bunu destekliyor (`DEBUG_HANG_CMD 1`): MCU `while(1)`'e girer, ~1 s sonra watchdog resetler, açılışta `{"type":"EVENT","evt":"WDT_RESET","val":1}` gelir ve `DUMP` içinde `WDT_RESET` kaydı görünür.

---

## 2. `sentry_agent.py` İçinden `sentry_model.py` Kullanımı (Ata İçin Hazır API)

```python
import csv, json
from sentry_model import SentryBiometricModel, make_ack_line

model = SentryBiometricModel(enroll_target=5)  # İlk 5 gerçek girişte profil öğrenir

def handle_avr_line(raw_line: str, ser, csv_writer):
    if not raw_line.startswith("{"):
        print("[AVR]", raw_line)  # DUMP çıktısı vb.
        return

    pkt = json.loads(raw_line)
    ptype = pkt.get("type")

    if ptype == "HB":
        ser.write(make_ack_line().encode("ascii"))

    elif ptype == "AUTH_REQ":
        res = model.evaluate_auth_request(pkt)
        ser.write(res.avr_json_line.encode("ascii"))
        csv_writer.writerow(res.to_csv_row(dt_ms=pkt.get("dt", [])))

        if res.decision == "OTP":
            print(f"\n>>> [TELEFON SMS / OTP] Keypad'den girin: {res.otp_code}# <<<\n")
        else:
            print(f"[SENTRY] Karar={res.decision} | R={res.risk_score_r:.2f} | {res.reason}")

    elif ptype in ("EVENT", "LOG"):
        model.notify_firmware_event(pkt.get("evt", ""), int(pkt.get("val", 0)))
```

Modelin birim testlerini çalıştırmak için:
```powershell
python ai_agent/sentry_model.py --selftest
```
