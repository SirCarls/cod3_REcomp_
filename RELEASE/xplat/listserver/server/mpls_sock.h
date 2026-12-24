/* mpls_sock.h: the standalone tools' UDP socket (see mpls_sock.c). [mp-listserver] 2026-12-14. MIT. */
#ifndef MPLS_SOCK_H
#define MPLS_SOCK_H
#include "mpls/mpls.h"
#include <stdint.h>
#include <stdlib.h>

typedef struct mpls_sock {
    intptr_t fd;
    int v6;
} mpls_sock;

int  mpls_sock_startup(void);
int  mpls_sock_open(mpls_sock *s, const mpls_addr *bind_addr);   /* NULL = [::]:0 dual-stack (or 0.0.0.0:0) */
uint16_t mpls_sock_port(const mpls_sock *s);
void mpls_sock_send(mpls_sock *s, const mpls_addr *to, const uint8_t *data, size_t size);
int  mpls_sock_recv(mpls_sock *s, uint8_t *data, size_t size, mpls_addr *from, int wait_ms);   /* bytes or 0 */
void mpls_sock_close(mpls_sock *s);
int  mpls_resolve(const char *host_port, uint16_t default_port, mpls_addr *out);   /* numbers or a DNS name */
#endif
