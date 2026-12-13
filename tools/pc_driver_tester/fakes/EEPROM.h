// Fake AVR internal EEPROM (1 KB on the ATmega328P).
#ifndef FAKE_EEPROM_H
#define FAKE_EEPROM_H

#include <stdint.h>
#include <string.h>

class FakeEEPROM {
public:
    uint8_t mem[1024];
    FakeEEPROM() { memset(mem, 0xFF, sizeof(mem)); }
    uint8_t read(int a) { return mem[a & 1023]; }
    void write(int a, uint8_t v) { mem[a & 1023] = v; }
    void update(int a, uint8_t v) { mem[a & 1023] = v; }
    template <typename T> T& get(int a, T& t) { memcpy(&t, &mem[a], sizeof(T)); return t; }
    template <typename T> const T& put(int a, const T& t) { memcpy(&mem[a], &t, sizeof(T)); return t; }
};
extern FakeEEPROM EEPROM;

#endif
