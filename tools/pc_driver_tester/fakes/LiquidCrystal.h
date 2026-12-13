// Fake LM016L 16x2 LCD: keeps the screen text and counts writes.
#ifndef FAKE_LIQUIDCRYSTAL_H
#define FAKE_LIQUIDCRYSTAL_H

#include <stdint.h>
#include <string.h>

extern char fake_lcd[2][17];
extern int  fake_lcd_prints;

class LiquidCrystal {
public:
    LiquidCrystal(uint8_t, uint8_t, uint8_t, uint8_t, uint8_t, uint8_t) {}
    void begin(uint8_t, uint8_t) {}
    void clear() { memset(fake_lcd, ' ', sizeof(fake_lcd)); fake_lcd[0][16] = fake_lcd[1][16] = 0; }
    void setCursor(uint8_t col, uint8_t row) { m_col = col; m_row = row; }
    void print(const char* s) {
        fake_lcd_prints++;
        while (*s && m_col < 16) fake_lcd[m_row & 1][m_col++] = *s++;
    }
private:
    uint8_t m_col = 0, m_row = 0;
};

#endif
