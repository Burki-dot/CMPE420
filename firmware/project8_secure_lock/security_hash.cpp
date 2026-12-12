#include "security_hash.h"

// FNV-1a 32-bit basis and prime
static const uint32_t FNV32_OFFSET_BASIS = 2166136261UL;
static const uint32_t FNV32_PRIME        = 16777619UL;

uint32_t security_hash_pin(const char* pin_buf, uint8_t pin_len, uint32_t salt) {
    uint32_t h = FNV32_OFFSET_BASIS;

    // Mix 32-bit salt byte-by-byte first (domain separation)
    for (uint8_t s = 0; s < 4U; s++) {
        uint8_t salt_byte = (uint8_t)((salt >> (s * 8U)) & 0xFFUL);
        h ^= (uint32_t)salt_byte;
        h *= FNV32_PRIME;
    }

    // Mix each PIN character
    for (uint8_t i = 0; i < pin_len; i++) {
        h ^= (uint32_t)((uint8_t)pin_buf[i]);
        h *= FNV32_PRIME;
    }

    // Mix length byte so prefix substrings cannot collide easily
    h ^= (uint32_t)pin_len;
    h *= FNV32_PRIME;

    // MurmurHash3 32-bit avalanche finalizer (fmix32)
    h ^= (h >> 16);
    h *= 0x85EBCA6BUL;
    h ^= (h >> 13);
    h *= 0xC2B2AE35UL;
    h ^= (h >> 16);

    return h;
}

bool security_hash_equal(uint32_t hash_a, uint32_t hash_b) {
    // Bitwise XOR across all 4 bytes ensures constant instruction count
    volatile uint32_t diff = hash_a ^ hash_b;
    return (diff == 0UL);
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
