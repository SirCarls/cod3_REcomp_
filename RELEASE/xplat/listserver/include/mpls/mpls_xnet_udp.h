/* mpls_xnet_udp.h: MPLS inside a game, on the shared UDP layer's published hooks (xplat/include/xplat/xnet_udp.h,
 * owned by the BRO lane). The list protocol runs only on the layer's host-side socket (xnet_udp_host_open), never on
 * a game socket, so the game never sees a list packet. Uses: xnet_udp_host_open, xnet_udp_send, xnet_udp_recv,
 * xnet_udp_close, xnet_udp_admit, xnet_udp_game_port, xnet_udp_lan_report.
 *
 * The shared layer's addresses are IPv4 (xnet_udp_addr): until it gains IPv6, a game reaches IPv4 list servers and
 * hosts only. The standalone server and the protocol speak both.
 * [mp-listserver] 2026-12-14. Project code, MIT. */
#ifndef MPLS_XNET_UDP_H
#define MPLS_XNET_UDP_H

#include "mpls/mpls.h"
#include "xplat/xnet_udp.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mpls_xnet {
    xnet_udp_socket *sock;
    mpls_node *node;
    mpls_callbacks user_callbacks;   /* the game's own callbacks, called after the adapter's */
    int report_rows;                 /* 1 = every browser row also goes to xnet_udp_lan_report (lan = 0) */
    /* The layer's group frames ("XNG") share this socket, so an MPLS punch opens the NAT mapping they use. The pump
     * looks at the magic before anything parses: "MPLS" goes to the node, "XNG" to this hook (if set), anything
     * else is dropped and counted. Datagrams over XNET_CRYPTO_MAX_PACKET (1400) are dropped whole by xnet_udp_recv. */
    void (*on_xng)(void *user, const xnet_udp_addr *from, const uint8_t *data, size_t size);
    void *xng_user;
    uint64_t dropped_unknown;        /* neither magic */
    uint64_t punched_seen;           /* introductions whose punch arrived (never admitted by this adapter) */
} mpls_xnet;

/* config->callbacks.send is filled in here; the rest of config is the game's. The list server's address is let in
 * under net_lan_only (xnet_udp_admit). 0 or an MPLS_E* / XNET_UDP_E* error (negative). */
int  mpls_xnet_start(mpls_xnet *x, const mpls_node_config *config, int report_rows);
/* Once a frame (or more): reads every waiting datagram (non-blocking), then runs the timers. Works by elapsed time,
 * never by how often it is called. */
void mpls_xnet_pump(mpls_xnet *x);
void mpls_xnet_stop(mpls_xnet *x);
/* The group code's hook for "XNG" frames arriving on the shared socket (NULL to remove). */
void mpls_xnet_set_xng_hook(mpls_xnet *x, void (*on_xng)(void *user, const xnet_udp_addr *from, const uint8_t *data,
                                                         size_t size), void *user);

/* A browser row as the shared layer's list entry (menukit::pc::Server's source): the game's address is the row's
 * IP with the host's game port. 0 when the row's address isn't IPv4. */
int  mpls_xnet_row_to_server(const mpls_browser_entry *row, xnet_udp_server *out);

#ifdef __cplusplus
}
#endif
#endif
