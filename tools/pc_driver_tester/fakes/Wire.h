// Fake TwoWire with a simulated 24C04 (512 B, 16-byte pages, 5 ms write
// cycle during which the chip NACKs, page-wrap on writes like the real part).
#ifndef FAKE_WIRE_H
#define FAKE_WIRE_H

#include <stdint.h>

class FakeWire {
public:
    void begin() {}
    void setClock(unsigned long) {}
    void beginTransmission(uint8_t addr);
    uint8_t write(uint8_t b);
    uint8_t endTransmission(bool stop = true);
    uint8_t requestFrom(uint8_t addr, uint8_t n);
    int available();
    int read();
};
extern FakeWire Wire;

// Test controls
extern uint8_t  fake_24c04[512];
extern bool     fake_bus_cut;          // SDA cut: every address NACKs
extern int      fake_page_cross_writes;// Writes that would wrap inside a page
extern int      fake_write_ops;

#endif
