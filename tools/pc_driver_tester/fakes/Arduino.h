// Minimal fake Arduino core so drivers_hw.cpp can be compiled and tested on a PC.
// Only what the drivers use is implemented. Not for the real build.
#ifndef FAKE_ARDUINO_H
#define FAKE_ARDUINO_H

#include <stdint.h>
#include <stdio.h>
#include <string>

#define HIGH 1
#define LOW  0
#define INPUT        0
#define OUTPUT       1
#define INPUT_PULLUP 2
#define A0 14
#define A1 15
#define A2 16
#define A3 17

#define F(s) (s)
#define noInterrupts()
#define interrupts()

// ---- Simulated clock (microseconds). Each micros()/millis() call advances
//      it slightly so bounded busy-wait loops terminate like on hardware.
extern uint64_t fake_time_us;
unsigned long micros(void);
unsigned long millis(void);

// ---- GPIO
void pinMode(uint8_t pin, uint8_t mode);
void digitalWrite(uint8_t pin, uint8_t val);
int  digitalRead(uint8_t pin);
extern uint8_t fake_pin_mode[32];
extern uint8_t fake_pin_level[32];
extern int     fake_key_row;   // Pressed key (-1 = none)
extern int     fake_key_col;

// ---- Serial: input queue + captured output
class FakeSerial {
public:
    std::string in;
    std::string out;
    void begin(unsigned long) {}
    int  available() { return (int)in.size(); }
    int  read() {
        if (in.empty()) return -1;
        int c = (unsigned char)in[0];
        in.erase(0, 1);
        return c;
    }
    void print(const char* s) { out += s; }
    void print(char c) { out += c; }
    void print(unsigned char v) { out += std::to_string((unsigned)v); }
    void print(int v) { out += std::to_string(v); }
    void print(unsigned int v) { out += std::to_string(v); }
    void print(long v) { out += std::to_string(v); }
    void print(unsigned long v) { out += std::to_string(v); }
    template <typename T> void println(T v) { print(v); out += "\r\n"; }
    void println() { out += "\r\n"; }
    void flush() {}
};
extern FakeSerial Serial;

#endif
