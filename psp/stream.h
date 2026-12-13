/*
 * stream.h - network protocol between the PSP and the phone (version 2).
 *
 * TCP, port STREAM_TCP_PORT:
 *   PSP   -> "PSP2"
 *   phone -> "PSS2" + 16 random bytes (nonce)          or "BLK!" (too many
 *                                                          wrong codes)
 *   PSP   -> HMAC-SHA256(pairing code, nonce + "PSPSTREAM"), 32 bytes
 *   phone -> "OK!!" + 8-byte session token             or "NO!!" (wrong code)
 *   then the PSP asks for each picture with one byte 'F', and the phone
 *   answers "PSF1" + uint32 little-endian length + JPEG (0 = unchanged).
 *   'K' asks for an immediate empty answer (keep-alive); 'C' / 'V' tell the
 *   phone that the PSP is now only a controller / shows pictures again.
 *   In "only controller" mode (no screen recording) the phone answers every
 *   'F' with "PSC1" + length 0: the PSP then acts only as a gamepad.
 *
 * UDP, port STREAM_UDP_PORT, about 60 times a second (16 bytes):
 *   'P', 2, uint32 LE buttons, analog X, analog Y, session token (8 bytes).
 *   Bit 31 of the buttons marks a PSP combo (SELECT + something) that is
 *   meant for this app, not for the game.
 *   The phone ignores packets without the current token.
 *
 * The pairing code (6 digits) is shown in the phone app and typed once on
 * the PSP; it is never sent over the air.
 *
 * On the PSP (PSP_BUILD) the firmware's sceNetInet functions are called
 * directly; on a PC standard sockets are used, for testing.
 */
#ifndef PSPSTREAM_STREAM_H
#define PSPSTREAM_STREAM_H

#include <stdint.h>

#define STREAM_TCP_PORT 38410
#define STREAM_UDP_PORT 38411
#define STREAM_MAX_FRAME (512 * 1024)
#define STREAM_CONTROLLER_ONLY (-20)   /* stream_receive: "be only a gamepad" */

typedef struct {
    int sock;
    uint8_t *buf;          /* STREAM_MAX_FRAME bytes, owned by the caller */
    char bad[40];          /* hex dump of an unexpected answer */
    int err;               /* last socket error code */
    uint8_t token[8];      /* session token after a successful handshake */
} Stream;

/* "192.168.43.1" -> address in network byte order; 0 on a bad string. */
uint32_t stream_parse_ip(const char *s);

/* Returns 0 when connected. */
int stream_connect(Stream *s, uint32_t ip, int port);

/*
 * Proves the pairing code. Returns 0 when accepted, -5 when some other
 * program answered, -6 for a wrong code, -7 when the phone is blocking
 * attempts for a minute, -2 if the connection broke.
 */
int stream_handshake(Stream *s, const char *code);

/* Asks the phone for one more frame. Returns 0 on success. */
int stream_request(Stream *s);

/* Other one-byte messages: 'K' keep-alive (answered with length 0),
   'C' controller mode on (no pictures wanted), 'V' pictures again. */
int stream_command(Stream *s, char c);

/* Waits for the next frame. Returns its length (0 = unchanged) or < 0. */
int stream_receive(Stream *s);

void stream_close(Stream *s);

/* Wakes up a thread blocked in stream_receive() on this socket. */
void stream_shutdown(int sock);

/* Port number in network byte order, for struct sockaddr_in. */
uint16_t stream_port_be(int port);

/* UDP socket for the buttons. stream_udp_send returns < 0 on error. */
int stream_udp_open(void);
int stream_udp_send(int sock, uint32_t ip, int port, const void *data, int len);
void stream_udp_close(int sock);

#define STREAM_INPUT_SIZE 16

/* Builds the 16-byte input packet. */
void stream_input_packet(uint8_t pkt[STREAM_INPUT_SIZE], uint32_t buttons, int lx, int ly,
                         const uint8_t token[8]);

#endif
