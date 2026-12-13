#ifndef SECURITY_HASH_H
#define SECURITY_HASH_H

#include <stdint.h>
#include <stdbool.h>
#include "config.h"

// ============================================================================
// Student 2: Cryptographic PIN Hashing & Constant-Time Verification Utilities
// ============================================================================

// Full SHA-256 (FIPS 180-4) over a short message. out must hold 32 bytes.
// Self-contained: no external library, builds for AVR and for the PC tester.
void security_sha256(const uint8_t* msg, uint8_t len, uint8_t out[32]);

// Salted PIN digest: SHA-256(salt[4, big-endian] || pin), truncated to
// PIN_HASH_LEN (16) bytes. The plaintext PIN is never stored.
void security_hash_pin(const char* pin_buf, uint8_t pin_len, uint32_t salt,
                       uint8_t out[PIN_HASH_LEN]);

// Constant-time digest equality check (no early exit -> no timing leak).
bool security_hash_equal(const uint8_t* hash_a, const uint8_t* hash_b);

// Constant-time fixed-length ASCII comparison for 4-digit OTP verification.
bool security_const_time_str_eq(const char* a, const char* b, uint8_t len);

// Compiler-safe RAM scrubbing so plaintext PINs/OTPs do not linger in SRAM.
void security_zero_memory(void* buf, uint8_t len);

#endif // SECURITY_HASH_H
