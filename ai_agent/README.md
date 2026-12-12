# Context-Aware Sentry AI Agent Klasörü (Student 4 — QA, Safety & AI Lead)

Bu klasöre Host PC üzerinde çalışacak Python ajanını (`sentry_agent.py`) ekle.

## AVR Firmware ile JSON Sözleşmesi (`9600 baud`)

1. **AVR'den Gelen Biyometrik Doğrulama İsteği:**
   Kullanıcı PIN'i doğru girdiğinde AVR `FSM_AGENT_WAIT` durumuna geçer ve şu satırı gönderir:
   ```json
   {"type":"AUTH_REQ","len":4,"fails":0,"tier":0,"dt":[185,210,192]}
   ```
   - `dt`: Tuşlar arası milisaniye geçiş süreleri ($\Delta t_1, \dots, \Delta t_{L-1}$).
   - **Kritik Süre Sınırı:** Firmware **Fail-Closed** olduğu için **2.5 saniye (`2500 ms`)** içinde yanıt dönülmezse kapı otomatik reddeder (`SENTRY OFFLINE`).

2. **Python Ajanının Döneceği Karar Satırı (`\n` ile bitmeli):**
   - Normal ritim ($Z \le \theta_{\text{normal}}$):
     `{"cmd":"GRANT"}\n`
   - Şüpheli ritim / tereddütlü giriş ($\theta_{\text{normal}} < Z \le \theta_{\text{attack}}$):
     `{"cmd":"OTP","code":"4829"}\n` *(Üretilen 4 haneli kodu Python konsoluna yazdır ki kullanıcı keypad'den girebilsin)*
   - Bot hızı ($\Delta t_i < 45\text{ ms}$) veya yüksek risk:
     `{"cmd":"LOCKOUT","sec":60}\n`
