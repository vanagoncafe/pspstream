/* stream.c - see stream.h */
#include "stream.h"

#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#if defined(__has_include)
#if __has_include(<netinet/tcp.h>)
#include <netinet/tcp.h>
#endif
#endif

uint16_t stream_port_be(int port)
{
    const uint8_t b[2] = { (uint8_t)(port >> 8), (uint8_t)port };
    uint16_t v;
    memcpy(&v, b, 2);
    return v;
}

uint32_t stream_parse_ip(const char *s)
{
    uint8_t b[4];
    int i;
    uint32_t v;
    for (i = 0; i < 4; i++) {
        int n = 0, digits = 0;
        while (*s >= '0' && *s <= '9') {
            n = n * 10 + (*s - '0');
            s++;
            digits++;
            if (n > 255) return 0;
        }
        if (!digits) return 0;
        b[i] = (uint8_t)n;
        if (i < 3) {
            if (*s != '.') return 0;
            s++;
        }
    }
    memcpy(&v, b, 4);        /* bytes already in network order */
    return v;
}

static int send_all(int sock, const void *data, int len)
{
    const uint8_t *p = (const uint8_t *)data;
    while (len > 0) {
        int n = (int)send(sock, p, (size_t)len, 0);
        if (n <= 0) return -1;
        p += n;
        len -= n;
    }
    return 0;
}

static int recv_all(int sock, void *data, int len)
{
    uint8_t *p = (uint8_t *)data;
    while (len > 0) {
        int n = (int)recv(sock, p, (size_t)len, 0);
        if (n <= 0) return -1;
        p += n;
        len -= n;
    }
    return 0;
}

static void keep_bad(Stream *s, const uint8_t *h, int n)
{
    int i;
    for (i = 0; i < n && i < (int)sizeof(s->bad) - 1; i++)
        s->bad[i] = (h[i] >= 32 && h[i] < 127) ? (char)h[i] : '.';
    s->bad[i] = 0;
}

int stream_connect(Stream *s, uint32_t ip, int port)
{
    struct sockaddr_in a;
    int sock, one = 1, rcv = 128 * 1024;

    s->sock = -1;
    s->bad[0] = 0;
    sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock < 0) return -1;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = stream_port_be(port);
    a.sin_addr.s_addr = ip;
#ifdef SO_RCVBUF
    setsockopt(sock, SOL_SOCKET, SO_RCVBUF, &rcv, sizeof(rcv));
#else
    (void)rcv;
#endif
    if (connect(sock, (struct sockaddr *)&a, sizeof(a)) < 0) {
        close(sock);
        return -2;
    }
#ifdef TCP_NODELAY
    setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
#else
    (void)one;
#endif
    if (send_all(sock, "PSP1", 4) < 0) {
        close(sock);
        return -3;
    }
    s->sock = sock;
    return 0;
}

int stream_handshake(Stream *s)
{
    uint8_t h[4];
    if (s->sock < 0) return -1;
    if (recv_all(s->sock, h, 4) < 0) return -2;
    if (memcmp(h, "PSS1", 4) != 0) {
        keep_bad(s, h, 4);
        return -5;
    }
    return 0;
}

int stream_request(Stream *s)
{
    if (s->sock < 0) return -1;
    return send_all(s->sock, "F", 1);
}

int stream_receive(Stream *s)
{
    uint8_t h[8];
    uint32_t len;
    if (s->sock < 0) return -1;
    if (recv_all(s->sock, h, 8) < 0) return -2;
    if (memcmp(h, "PSF1", 4) != 0) {
        keep_bad(s, h, 8);
        return -3;
    }
    len = (uint32_t)h[4] | ((uint32_t)h[5] << 8) | ((uint32_t)h[6] << 16) | ((uint32_t)h[7] << 24);
    if (len > STREAM_MAX_FRAME) return -4;
    if (len && recv_all(s->sock, s->buf, (int)len) < 0) return -2;
    return (int)len;
}

void stream_close(Stream *s)
{
    if (s->sock >= 0) {
        stream_shutdown(s->sock);
        close(s->sock);
    }
    s->sock = -1;
}

void stream_shutdown(int sock)
{
#ifdef SHUT_RDWR
    shutdown(sock, SHUT_RDWR);
#else
    shutdown(sock, 2);
#endif
}

void stream_input_packet(uint8_t pkt[8], uint32_t buttons, int lx, int ly)
{
    pkt[0] = 'P';
    pkt[1] = 1;
    pkt[2] = (uint8_t)buttons;
    pkt[3] = (uint8_t)(buttons >> 8);
    pkt[4] = (uint8_t)(buttons >> 16);
    pkt[5] = (uint8_t)(buttons >> 24);
    pkt[6] = (uint8_t)lx;
    pkt[7] = (uint8_t)ly;
}
