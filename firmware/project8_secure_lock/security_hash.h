#ifndef SECURITY_HASH_H
#define SECURITY_HASH_H

#include <stdint.h>
#include <stdbool.h>

// ============================================================================
// Student 2: Cryptographic PIN Hashing & Constant-Time Verification Utilities
// ============================================================================

// Computes a 32-bit salted FNV-1a + avalanche digest over an ASCII PIN buffer.
uint32_t security_hash_pin(const char* pin_buf, uint8_t pin_len, uint32_t salt);

// Constant-time 32-bit digest equality check (prevents timing side-channels).
bool security_hash_equal(uint32_t hash_a, uint32_t hash_b);

// Constant-time fixed-length ASCII comparison for 4-digit OTP verification.
bool security_const_time_str_eq(const char* a, const char* b, uint8_t len);

// Compiler-safe RAM scrubbing so plaintext PINs/OTPs do not linger in SRAM.
void security_zero_memory(void* buf, uint8_t len);

#endif // SECURITY_HASH_H
