#ifndef VNC_DES_H
#define VNC_DES_H

/* DES for VNC authentication. */

#include <stdint.h>

/* Encrypts one 8-byte block with a standard DES key. */
void vnc_des_encrypt(const uint8_t key[8], const uint8_t in[8],
                     uint8_t out[8]);

/* The response to a 16-byte challenge: two ECB blocks under the password
 * (first 8 characters, zero padded) with each key byte bit-reversed. */
void vnc_auth_response(const char *password, const uint8_t challenge[16],
                       uint8_t response[16]);

#endif
