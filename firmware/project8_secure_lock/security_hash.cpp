#include "security_hash.h"

#ifdef __AVR__
#include <avr/pgmspace.h>
#define SHA_K_READ(i) pgm_read_dword(&SHA256_K[(i)])
#define SHA_K_ATTR    PROGMEM   // Keep the 256-byte table in flash, not SRAM
#else
#define SHA_K_READ(i) (SHA256_K[(i)])
#define SHA_K_ATTR
#endif

// ---- SHA-256 round constants (FIPS 180-4, section 4.2.2) -------------------
static const uint32_t SHA256_K[64] SHA_K_ATTR = {
    0x428a2f98UL, 0x71374491UL, 0xb5c0fbcfUL, 0xe9b5dba5UL, 0x3956c25bUL, 0x59f111f1UL, 0x923f82a4UL, 0xab1c5ed5UL,
    0xd807aa98UL, 0x12835b01UL, 0x243185beUL, 0x550c7dc3UL, 0x72be5d74UL, 0x80deb1feUL, 0x9bdc06a7UL, 0xc19bf174UL,
    0xe49b69c1UL, 0xefbe4786UL, 0x0fc19dc6UL, 0x240ca1ccUL, 0x2de92c6fUL, 0x4a7484aaUL, 0x5cb0a9dcUL, 0x76f988daUL,
    0x983e5152UL, 0xa831c66dUL, 0xb00327c8UL, 0xbf597fc7UL, 0xc6e00bf3UL, 0xd5a79147UL, 0x06ca6351UL, 0x14292967UL,
    0x27b70a85UL, 0x2e1b2138UL, 0x4d2c6dfcUL, 0x53380d13UL, 0x650a7354UL, 0x766a0abbUL, 0x81c2c92eUL, 0x92722c85UL,
    0xa2bfe8a1UL, 0xa81a664bUL, 0xc24b8b70UL, 0xc76c51a3UL, 0xd192e819UL, 0xd6990624UL, 0xf40e3585UL, 0x106aa070UL,
    0x19a4c116UL, 0x1e376c08UL, 0x2748774cUL, 0x34b0bcb5UL, 0x391c0cb3UL, 0x4ed8aa4aUL, 0x5b9cca4fUL, 0x682e6ff3UL,
    0x748f82eeUL, 0x78a5636fUL, 0x84c87814UL, 0x8cc70208UL, 0x90befffaUL, 0xa4506cebUL, 0xbef9a3f7UL, 0xc67178f2UL
};

static inline uint32_t rotr32(uint32_t x, uint8_t n) {
    return (x >> n) | (x << (32U - n));
}

// Compresses one 64-byte block. Uses a rolling 16-word message schedule
// (64 bytes of stack instead of 256) to fit the ATmega328P's 2 KB SRAM.
static void sha256_compress(uint32_t state[8], const uint8_t block[64]) {
    uint32_t w[16];
    for (uint8_t i = 0U; i < 16U; i++) {
        w[i] = ((uint32_t)block[i * 4U] << 24) | ((uint32_t)block[i * 4U + 1U] << 16) |
               ((uint32_t)block[i * 4U + 2U] << 8) | (uint32_t)block[i * 4U + 3U];
    }

    uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    uint32_t e = state[4], f = state[5], g = state[6], h = state[7];

    for (uint8_t t = 0U; t < 64U; t++) {
        uint32_t wt;
        if (t < 16U) {
            wt = w[t];
        } else {
            uint32_t w15 = w[(t - 15U) & 15U];
            uint32_t w2  = w[(t - 2U) & 15U];
            uint32_t s0  = rotr32(w15, 7) ^ rotr32(w15, 18) ^ (w15 >> 3);
            uint32_t s1  = rotr32(w2, 17) ^ rotr32(w2, 19) ^ (w2 >> 10);
            wt = w[t & 15U] + s0 + w[(t - 7U) & 15U] + s1;
            w[t & 15U] = wt;
        }

        uint32_t S1  = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        uint32_t ch  = (e & f) ^ (~e & g);
        uint32_t t1  = h + S1 + ch + SHA_K_READ(t) + wt;
        uint32_t S0  = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2  = S0 + maj;

        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }

    state[0] += a; state[1] += b; state[2] += c; state[3] += d;
    state[4] += e; state[5] += f; state[6] += g; state[7] += h;

    security_zero_memory(w, sizeof(w));
}

void security_sha256(const uint8_t* msg, uint8_t len, uint8_t out[32]) {
    uint32_t state[8] = {
        0x6a09e667UL, 0xbb67ae85UL, 0x3c6ef372UL, 0xa54ff53aUL,
        0x510e527fUL, 0x9b05688cUL, 0x1f83d9abUL, 0x5be0cd19UL
    };
    uint8_t block[64];
    uint8_t used = 0U;

    // Full 64-byte blocks
    uint8_t pos = 0U;
    while ((uint8_t)(len - pos) >= 64U) {
        sha256_compress(state, &msg[pos]);
        pos = (uint8_t)(pos + 64U);
    }

    // Final block(s) with padding: 0x80, zeros, 64-bit big-endian bit length
    while (pos < len) {
        block[used++] = msg[pos++];
    }
    block[used++] = 0x80U;
    if (used > 56U) {
        while (used < 64U) { block[used++] = 0U; }
        sha256_compress(state, block);
        used = 0U;
    }
    while (used < 56U) { block[used++] = 0U; }

    uint32_t bit_len = (uint32_t)len * 8UL;  // len <= 255 -> fits in 32 bits
    block[56] = 0U; block[57] = 0U; block[58] = 0U; block[59] = 0U;
    block[60] = (uint8_t)(bit_len >> 24);
    block[61] = (uint8_t)(bit_len >> 16);
    block[62] = (uint8_t)(bit_len >> 8);
    block[63] = (uint8_t)(bit_len);
    sha256_compress(state, block);

    for (uint8_t i = 0U; i < 8U; i++) {
        out[i * 4U]      = (uint8_t)(state[i] >> 24);
        out[i * 4U + 1U] = (uint8_t)(state[i] >> 16);
        out[i * 4U + 2U] = (uint8_t)(state[i] >> 8);
        out[i * 4U + 3U] = (uint8_t)(state[i]);
    }

    security_zero_memory(block, sizeof(block));
    security_zero_memory(state, sizeof(state));
}

void security_hash_pin(const char* pin_buf, uint8_t pin_len, uint32_t salt,
                       uint8_t out[PIN_HASH_LEN]) {
    // Message = salt (4 bytes, big-endian) || PIN digits
    uint8_t msg[4U + MAX_PIN_LEN];
    uint8_t n = (pin_len > MAX_PIN_LEN) ? MAX_PIN_LEN : pin_len;

    msg[0] = (uint8_t)(salt >> 24);
    msg[1] = (uint8_t)(salt >> 16);
    msg[2] = (uint8_t)(salt >> 8);
    msg[3] = (uint8_t)(salt);
    for (uint8_t i = 0U; i < n; i++) {
        msg[4U + i] = (uint8_t)pin_buf[i];
    }

    uint8_t digest[32];
    security_sha256(msg, (uint8_t)(4U + n), digest);
    for (uint8_t i = 0U; i < PIN_HASH_LEN; i++) {
        out[i] = digest[i];
    }

    security_zero_memory(msg, sizeof(msg));
    security_zero_memory(digest, sizeof(digest));
}

bool security_hash_equal(const uint8_t* hash_a, const uint8_t* hash_b) {
    // OR together the XOR of every byte: always touches all PIN_HASH_LEN bytes
    volatile uint8_t diff = 0U;
    for (uint8_t i = 0U; i < PIN_HASH_LEN; i++) {
        diff |= (uint8_t)(hash_a[i] ^ hash_b[i]);
    }
    return (diff == 0U);
}

bool security_const_time_str_eq(const char* a, const char* b, uint8_t len) {
    volatile uint8_t diff = 0U;
    for (uint8_t i = 0; i < len; i++) {
        diff |= (uint8_t)((uint8_t)a[i] ^ (uint8_t)b[i]);
    }
    return (diff == 0U);
}

void security_zero_memory(void* buf, uint8_t len) {
    volatile uint8_t* p = (volatile uint8_t*)buf;
    for (uint8_t i = 0; i < len; i++) {
        p[i] = 0U;
    }
}
