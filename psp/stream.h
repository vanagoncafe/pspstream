/*
 * stream.h - network protocol between the PSP and the phone.
 *
 * PSP -> phone, TCP port STREAM_TCP_PORT:
 *     "PSP1" once after connecting, then one byte 'F' per frame wanted.
 * phone -> PSP, TCP:
 *     "PSS1" right after the PSP's "PSP1" (proves it is our app answering),
 *     for every 'F': "PSF1" + uint32 little-endian length + JPEG bytes.
 *     A length of 0 means "screen unchanged, keep the last picture".
 * PSP -> phone, UDP port STREAM_UDP_PORT, about 60 times a second:
 *     'P', 1, uint32 little-endian PSP buttons, analog X, analog Y.
 *
 * On the PSP (PSP_BUILD) it calls the firmware's sceNetInet functions
 * directly; on a PC it uses standard sockets, for testing.
 */
#ifndef PSPSTREAM_STREAM_H
#define PSPSTREAM_STREAM_H

#include <stdint.h>

#define STREAM_TCP_PORT 38410
#define STREAM_UDP_PORT 38411
#define STREAM_MAX_FRAME (512 * 1024)

typedef struct {
    int sock;
    uint8_t *buf;          /* STREAM_MAX_FRAME bytes, owned by the caller */
    char bad[40];          /* hex dump of an unexpected answer */
    int err;               /* last socket error code */
} Stream;

/* "192.168.43.1" -> address in network byte order; 0 on a bad string. */
uint32_t stream_parse_ip(const char *s);

/* Returns 0 when connected. */
int stream_connect(Stream *s, uint32_t ip, int port);

/* Waits for the phone's "PSS1". 0 = ok, -5 = some other program answered. */
int stream_handshake(Stream *s);

/* Asks the phone for one more frame. Returns 0 on success. */
int stream_request(Stream *s);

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

/* Builds the 8-byte input packet. */
void stream_input_packet(uint8_t pkt[8], uint32_t buttons, int lx, int ly);

#endif
