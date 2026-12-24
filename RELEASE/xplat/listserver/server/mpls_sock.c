/* mpls_sock.c: the standalone tools' UDP socket (mpls-server, mpls-probe): one dual-stack IPv6 socket that also takes
 * IPv4 (v4-mapped addresses are given to the library as plain IPv4), or an IPv4-only socket where IPv6 is missing.
 * POSIX on Linux, Winsock on Windows. Games never use this: they use the shared UDP layer (mpls_xnet_udp.c).
 * [mp-listserver] 2026-12-14. Project code, MIT. */
#include "mpls_sock.h"

#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
typedef int socklen_t;
#define CLOSESOCK closesocket
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#define CLOSESOCK close
#endif

int mpls_sock_startup(void)
{
#if defined(_WIN32)
    WSADATA wsa;
    return WSAStartup(MAKEWORD(2, 2), &wsa) == 0 ? 0 : -1;
#else
    return 0;
#endif
}

static void to_sockaddr(const mpls_addr *a, int v6sock, struct sockaddr_storage *ss, socklen_t *len)
{
    memset(ss, 0, sizeof *ss);
    if (v6sock) {
        struct sockaddr_in6 *s6 = (struct sockaddr_in6 *)ss;
        s6->sin6_family = AF_INET6;
        s6->sin6_port = htons(a->port);
        if (a->family == 4) {   /* ::ffff:a.b.c.d */
            s6->sin6_addr.s6_addr[10] = 0xFF;
            s6->sin6_addr.s6_addr[11] = 0xFF;
            memcpy(&s6->sin6_addr.s6_addr[12], a->ip, 4);
        } else {
            memcpy(&s6->sin6_addr, a->ip, 16);
        }
        *len = sizeof *s6;
    } else {
        struct sockaddr_in *s4 = (struct sockaddr_in *)ss;
        s4->sin_family = AF_INET;
        s4->sin_port = htons(a->port);
        memcpy(&s4->sin_addr, a->ip, 4);
        *len = sizeof *s4;
    }
}

static int from_sockaddr(const struct sockaddr_storage *ss, mpls_addr *a)
{
    static const uint8_t mapped[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF};
    memset(a, 0, sizeof *a);
    if (ss->ss_family == AF_INET) {
        const struct sockaddr_in *s4 = (const struct sockaddr_in *)ss;
        a->family = 4;
        memcpy(a->ip, &s4->sin_addr, 4);
        a->port = ntohs(s4->sin_port);
        return 1;
    }
    if (ss->ss_family == AF_INET6) {
        const struct sockaddr_in6 *s6 = (const struct sockaddr_in6 *)ss;
        if (!memcmp(&s6->sin6_addr, mapped, 12)) {
            a->family = 4;
            memcpy(a->ip, &s6->sin6_addr.s6_addr[12], 4);
        } else {
            a->family = 6;
            memcpy(a->ip, &s6->sin6_addr, 16);
        }
        a->port = ntohs(s6->sin6_port);
        return 1;
    }
    return 0;
}

int mpls_sock_open(mpls_sock *s, const mpls_addr *bind_addr)
{
    struct sockaddr_storage ss;
    socklen_t len;
    int off = 0;
    mpls_addr any;

    s->fd = -1;
    s->v6 = bind_addr ? bind_addr->family == 6 : 1;
    if (!bind_addr) {
        memset(&any, 0, sizeof any);
        any.family = 6;
        bind_addr = &any;
    }
    s->fd = (intptr_t)socket(s->v6 ? AF_INET6 : AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s->fd < 0 && s->v6 && bind_addr == &any) {   /* no IPv6 here: IPv4 only */
        s->v6 = 0;
        any.family = 4;
        s->fd = (intptr_t)socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    }
    if (s->fd < 0)
        return -1;
    if (s->v6)   /* both families on one socket when bound to [::] */
        setsockopt((int)s->fd, IPPROTO_IPV6, IPV6_V6ONLY, (const char *)&off, sizeof off);
    to_sockaddr(bind_addr, s->v6, &ss, &len);
    if (bind((int)s->fd, (struct sockaddr *)&ss, len) != 0) {
        CLOSESOCK((int)s->fd);
        s->fd = -1;
        return -1;
    }
#if defined(_WIN32)
    {
        u_long nb = 1;
        ioctlsocket((SOCKET)s->fd, FIONBIO, &nb);
    }
#else
    fcntl((int)s->fd, F_SETFL, fcntl((int)s->fd, F_GETFL) | O_NONBLOCK);
#endif
    return 0;
}

uint16_t mpls_sock_port(const mpls_sock *s)
{
    struct sockaddr_storage ss;
    socklen_t len = sizeof ss;
    mpls_addr a;
    if (getsockname((int)s->fd, (struct sockaddr *)&ss, &len) != 0 || !from_sockaddr(&ss, &a))
        return 0;
    return a.port;
}

void mpls_sock_send(mpls_sock *s, const mpls_addr *to, const uint8_t *data, size_t size)
{
    struct sockaddr_storage ss;
    socklen_t len;
    if (s->fd < 0 || (!s->v6 && to->family != 4))
        return;
    to_sockaddr(to, s->v6, &ss, &len);
    sendto((int)s->fd, (const char *)data, (int)size, 0, (struct sockaddr *)&ss, len);
}

int mpls_sock_recv(mpls_sock *s, uint8_t *data, size_t size, mpls_addr *from, int wait_ms)
{
    struct sockaddr_storage ss;
    socklen_t len = sizeof ss;
    int n;
#if defined(_WIN32)
    fd_set set;
    struct timeval tv;
    FD_ZERO(&set);
    FD_SET((SOCKET)s->fd, &set);
    tv.tv_sec = wait_ms / 1000;
    tv.tv_usec = (wait_ms % 1000) * 1000;
    if (wait_ms > 0 && select(0, &set, NULL, NULL, &tv) <= 0)
        return 0;
#else
    struct pollfd p;
    p.fd = (int)s->fd;
    p.events = POLLIN;
    if (wait_ms > 0 && poll(&p, 1, wait_ms) <= 0)
        return 0;
#endif
    /* one byte more than the protocol allows, so an oversized datagram is seen as oversized, not cut */
    n = (int)recvfrom((int)s->fd, (char *)data, (int)size, 0, (struct sockaddr *)&ss, &len);
    if (n <= 0 || !from_sockaddr(&ss, from))
        return 0;
    return n;
}

void mpls_sock_close(mpls_sock *s)
{
    if (s->fd >= 0)
        CLOSESOCK((int)s->fd);
    s->fd = -1;
}

int mpls_resolve(const char *host_port, uint16_t default_port, mpls_addr *out)
{
    char host[256];
    const char *colon;
    struct addrinfo hints, *res = NULL, *ai;
    uint16_t port = default_port;
    size_t n;

    if (mpls_addr_parse(host_port, default_port, out) == MPLS_OK)
        return 0;
    /* a name: "name" or "name:port" */
    colon = strrchr(host_port, ':');
    n = colon ? (size_t)(colon - host_port) : strlen(host_port);
    if (!n || n >= sizeof host)
        return -1;
    memcpy(host, host_port, n);
    host[n] = 0;
    if (colon) {
        long p = strtol(colon + 1, NULL, 10);
        if (p <= 0 || p > 65535)
            return -1;
        port = (uint16_t)p;
    }
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(host, NULL, &hints, &res) != 0)
        return -1;
    for (ai = res; ai; ai = ai->ai_next) {
        struct sockaddr_storage ss;
        memset(&ss, 0, sizeof ss);
        memcpy(&ss, ai->ai_addr, ai->ai_addrlen < sizeof ss ? ai->ai_addrlen : sizeof ss);
        if (from_sockaddr(&ss, out)) {
            out->port = port;
            freeaddrinfo(res);
            return 0;
        }
    }
    freeaddrinfo(res);
    return -1;
}
