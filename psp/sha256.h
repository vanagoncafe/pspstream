/* sha256.h - SHA-256 and HMAC-SHA256, used to prove the pairing code. */
#ifndef PSPSTREAM_SHA256_H
#define PSPSTREAM_SHA256_H

#include <stdint.h>

void sha256(const uint8_t *data, int len, uint8_t out[32]);
void hmac_sha256(const uint8_t *key, int keylen, const uint8_t *msg, int msglen, uint8_t out[32]);

#endif
