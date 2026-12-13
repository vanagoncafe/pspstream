/* stream.c - see stream.h */
#include "stream.h"
#include "sha256.h"

#include <string.h>
#include <stdio.h>

#ifdef PSP_BUILD
/*
 * On the PSP we call the firmware's own socket functions directly, with
 * the BSD address layout the firmware expects (length byte first). This
 * avoids the C library's socket layer.
 */
typedef struct {
    uint8_t len;
    uint8_t family;
    uint16_t port;
    uint32_t addr;
    uint8_t zero[8];
} net_addr;

int sceNetInetSocket(int domain, int type, int protocol);
int sceNetInetConnect(int s, const void *addr, unsigned int addrlen);
int sceNetInetSend(int s, const void *buf, unsigned int len, int flags);
int sceNetInetRecv(int s, void *buf, unsigned int len, int flags);
int sceNetInetSendto(int s, const void *buf, unsigned int len, int flags,
                     const void *to, unsigned int tolen);
int sceNetInetClose(int s);
int sceNetInetShutdown(int s, int how);
int sceNetInetSetsockopt(int s, int level, int optname, const void *optval, unsigned int optlen);
int sceNetInetGetErrno(void);

#define N_AF_INET 2
#define N_SOCK_STREAM 1
#define N_SOCK_DGRAM 2
#define N_SOL_SOCKET 0xFFFF
#define N_SO_RCVBUF 0x1002
#define N_IPPROTO_TCP 6
#define N_TCP_NODELAY 1

#define n_socket(t) sceNetInetSocket(N_AF_INET, (t), 0)
#define n_connect(s, a) sceNetInetConnect((s), (a), sizeof(net_addr))
#define n_send(s, b, l) sceNetInetSend((s), (b), (unsigned int)(l), 0)
#define n_recv(s, b, l) sceNetInetRecv((s), (b), (unsigned int)(l), 0)
#define n_sendto(s, b, l, a) sceNetInetSendto((s), (b), (unsigned int)(l), 0, (a), sizeof(net_addr))
#define n_close(s) sceNetInetClose(s)
#define n_shutdown(s) sceNetInetShutdown((s), 2)
#define n_errno() sceNetInetGetErrno()

static void fill_addr(net_addr *a, uint32_t ip, int port)
{
    memset(a, 0, sizeof(*a));
    a->len = sizeof(*a);
    a->family = N_AF_INET;
    a->port = stream_port_be(port);
    a->addr = ip;
}

static void tune_tcp(int sock)
{
    int one = 1, rcv = 64 * 1024;
    sceNetInetSetsockopt(sock, N_SOL_SOCKET, N_SO_RCVBUF, &rcv, sizeof(rcv));
    sceNetInetSetsockopt(sock, N_IPPROTO_TCP, N_TCP_NODELAY, &one, sizeof(one));
}

#else
/* Standard sockets, for testing on a PC. */
#include <errno.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>

typedef struct sockaddr_in net_addr;

#define N_SOCK_STREAM SOCK_STREAM
#define N_SOCK_DGRAM SOCK_DGRAM
#define n_socket(t) socket(AF_INET, (t), 0)
#define n_connect(s, a) connect((s), (const struct sockaddr *)(a), sizeof(net_addr))
#define n_send(s, b, l) (int)send((s), (b), (size_t)(l), 0)
#define n_recv(s, b, l) (int)recv((s), (b), (size_t)(l), 0)
#define n_sendto(s, b, l, a) (int)sendto((s), (b), (size_t)(l), 0, (const struct sockaddr *)(a), sizeof(net_addr))
#define n_close(s) close(s)
#define n_shutdown(s) shutdown((s), SHUT_RDWR)
#define n_errno() errno

static void fill_addr(net_addr *a, uint32_t ip, int port)
{
    memset(a, 0, sizeof(*a));
    a->sin_family = AF_INET;
    a->sin_port = stream_port_be(port);
    a->sin_addr.s_addr = ip;
}

static void tune_tcp(int sock)
{
    int one = 1;
    setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
}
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

static int send_all(Stream *s, const void *data, int len)
{
    const uint8_t *p = (const uint8_t *)data;
    while (len > 0) {
        int n = n_send(s->sock, p, len);
        if (n <= 0) {
            s->err = n < 0 ? n_errno() : 0;
            return -1;
        }
        p += n;
        len -= n;
    }
    return 0;
}

static int recv_all(Stream *s, void *data, int len)
{
    uint8_t *p = (uint8_t *)data;
    while (len > 0) {
        int n = n_recv(s->sock, p, len);
        if (n <= 0 || n > len) {
            s->err = n < 0 ? n_errno() : n;
            return -1;
        }
        p += n;
        len -= n;
    }
    return 0;
}

/* Remembers an unexpected answer as hex, for the error screen. */
static void keep_bad(Stream *s, const uint8_t *h, int n)
{
    int i, o = 0;
    for (i = 0; i < n && o + 4 < (int)sizeof(s->bad); i++)
        o += snprintf(s->bad + o, sizeof(s->bad) - (size_t)o, i ? " %02X" : "%02X", h[i]);
    s->bad[o] = 0;
}

int stream_connect(Stream *s, uint32_t ip, int port)
{
    net_addr a;
    int sock;

    s->sock = -1;
    s->bad[0] = 0;
    s->err = 0;
    sock = n_socket(N_SOCK_STREAM);
    if (sock < 0) {
        s->err = n_errno();
        return -1;
    }
    fill_addr(&a, ip, port);
    if (n_connect(sock, &a) < 0) {
        s->err = n_errno();
        n_close(sock);
        return -2;
    }
    tune_tcp(sock);
    s->sock = sock;
    if (send_all(s, "PSP2", 4) < 0) {
        n_close(sock);
        s->sock = -1;
        return -3;
    }
    return 0;
}

int stream_handshake(Stream *s, const char *code)
{
    uint8_t h[4], nonce[16 + 9], mac[32];
    if (s->sock < 0) return -1;
    if (recv_all(s, h, 4) < 0) return -2;
    if (memcmp(h, "BLK!", 4) == 0) return -7;
    if (memcmp(h, "PSS2", 4) != 0) {
        keep_bad(s, h, 4);
        return -5;
    }
    if (recv_all(s, nonce, 16) < 0) return -2;
    memcpy(nonce + 16, "PSPSTREAM", 9);
    hmac_sha256((const uint8_t *)code, (int)strlen(code), nonce, 16 + 9, mac);
    if (send_all(s, mac, 32) < 0) return -2;
    if (recv_all(s, h, 4) < 0) return -2;
    if (memcmp(h, "NO!!", 4) == 0) return -6;
    if (memcmp(h, "BLK!", 4) == 0) return -7;
    if (memcmp(h, "OK!!", 4) != 0) {
        keep_bad(s, h, 4);
        return -5;
    }
    if (recv_all(s, s->token, 8) < 0) return -2;
    return 0;
}

int stream_request(Stream *s)
{
    if (s->sock < 0) return -1;
    return send_all(s, "F", 1);
}

int stream_command(Stream *s, char c)
{
    if (s->sock < 0) return -1;
    return send_all(s, &c, 1);
}

int stream_receive(Stream *s)
{
    uint8_t h[8];
    uint32_t len;
    if (s->sock < 0) return -1;
    if (recv_all(s, h, 8) < 0) return -2;
    len = (uint32_t)h[4] | ((uint32_t)h[5] << 8) | ((uint32_t)h[6] << 16) | ((uint32_t)h[7] << 24);
    if (memcmp(h, "PSC1", 4) == 0 && len == 0) return STREAM_CONTROLLER_ONLY;
    if (memcmp(h, "PSF1", 4) != 0) {
        keep_bad(s, h, 8);
        return -3;
    }
    if (len > STREAM_MAX_FRAME) return -4;
    if (len && recv_all(s, s->buf, (int)len) < 0) return -2;
    return (int)len;
}

void stream_close(Stream *s)
{
    if (s->sock >= 0) {
        n_shutdown(s->sock);
        n_close(s->sock);
    }
    s->sock = -1;
}

void stream_shutdown(int sock)
{
    n_shutdown(sock);
}

int stream_udp_open(void)
{
    return n_socket(N_SOCK_DGRAM);
}

int stream_udp_send(int sock, uint32_t ip, int port, const void *data, int len)
{
    net_addr a;
    fill_addr(&a, ip, port);
    return n_sendto(sock, data, len, &a);
}

void stream_udp_close(int sock)
{
    if (sock >= 0) n_close(sock);
}

void stream_input_packet(uint8_t pkt[STREAM_INPUT_SIZE], uint32_t buttons, int lx, int ly,
                         const uint8_t token[8])
{
    pkt[0] = 'P';
    pkt[1] = 2;
    pkt[2] = (uint8_t)buttons;
    pkt[3] = (uint8_t)(buttons >> 8);
    pkt[4] = (uint8_t)(buttons >> 16);
    pkt[5] = (uint8_t)(buttons >> 24);
    pkt[6] = (uint8_t)lx;
    pkt[7] = (uint8_t)ly;
    memcpy(pkt + 8, token, 8);
}
