/* mpls_xnet_group.c: see mpls_xnet_group.h. [waw-decomp/bro1-native1] 2026-12-15. Project code, MIT.
 * [mp-listserver] 2026-12-15 review (hostile input): relayed bytes and relay channels belong to the group code only
 * (an "XNG" frame never reaches the game, relayed or not); a channel the group refuses is closed and not reported;
 * the secret key is wiped with sodium_memzero (a plain memset of a dead buffer may be optimized away). */
#include "mpls/mpls_xnet_group.h"

#include <sodium.h>
#include <string.h>

/* one node per process, as the layer is one per process */
static mpls_xnet *group_node;
static mpls_callbacks game_callbacks;    /* the game's own, called after the group's */

static int to_xnet(const mpls_addr *in, xnet_udp_addr *out)
{
    if (in->family != 4)
        return 0;                        /* the shared layer is IPv4 today */
    memcpy(&out->ip, in->ip, 4);         /* network order both sides */
    out->port = in->port;
    return 1;
}

static void on_xng(void *user, const xnet_udp_addr *from, const uint8_t *data, size_t size)
{
    (void)user;
    xnet_udp_group_input(from, data, size);
}

static void on_punched(void *user, const mpls_addr *peer, const uint8_t peer_pk[MPLS_KEY_BYTES])
{
    xnet_udp_addr a;

    if (to_xnet(peer, &a))
        xnet_udp_group_punched(&a, peer_pk);   /* bound only to the member expected to have that key */
    if (game_callbacks.on_punched)
        game_callbacks.on_punched(user, peer, peer_pk);
}

/* Relay channels are the group code's: the game is not told about them and never sees their bytes. */
static void on_relay_open(void *user, uint32_t channel, const uint8_t peer_pk[MPLS_KEY_BYTES])
{
    (void)user;
    if (xnet_udp_group_relay_open(channel, peer_pk) != XNET_UDP_OK && group_node && group_node->node)
        mpls_node_relay_close(group_node->node, channel);   /* a key we don't expect: the channel isn't kept */
}

static void on_relay_data(void *user, uint32_t channel, const uint8_t *data, size_t size)
{
    (void)user;
    xnet_udp_group_relay_data(channel, data, size);   /* the same magic check and open as a direct frame */
}

static void on_relay_closed(void *user, uint32_t channel)
{
    (void)user;
    xnet_udp_group_relay_closed(channel);
}

static int reach(void *user, const uint8_t peer_key[32], int relay)
{
    (void)user;
    if (!group_node || !group_node->node)
        return MPLS_EINVAL;
    return relay ? mpls_node_relay_open(group_node->node, peer_key) : mpls_node_punch(group_node->node, peer_key);
}

static int relay_send(void *user, uint32_t channel, const void *frame, size_t size)
{
    (void)user;
    if (!group_node || !group_node->node)
        return MPLS_EINVAL;
    return mpls_node_relay_send(group_node->node, channel, frame, size);   /* MPLS_ESIZE over 1100: never split */
}

int mpls_xnet_group_start(mpls_xnet *x, const mpls_node_config *config, int report_rows)
{
    mpls_node_config c = *config;
    uint8_t pk[32], sk[32];
    xnet_udp_group_transport tr;
    int e;

    e = xnet_udp_group_identity(pk, sk);
    if (e != XNET_UDP_OK)
        return -e;
    e = mpls_keypair_from_secret(sk, &c.identity);
    sodium_memzero(sk, sizeof sk);
    if (e != MPLS_OK || memcmp(c.identity.pk, pk, sizeof pk) != 0) {
        sodium_memzero(&c.identity, sizeof c.identity);
        return e != MPLS_OK ? e : MPLS_ECRYPTO;     /* one identity or none */
    }
    game_callbacks = config->callbacks;
    c.callbacks.on_punched = on_punched;
    c.callbacks.on_relay_open = on_relay_open;
    c.callbacks.on_relay_data = on_relay_data;
    c.callbacks.on_relay_closed = on_relay_closed;
    if (group_node)
        return MPLS_EBUSY;                        /* one per process, as the layer is */
    e = mpls_xnet_start(x, &c, report_rows);
    sodium_memzero(&c.identity, sizeof c.identity);
    if (e != MPLS_OK)
        return e;
    group_node = x;
    mpls_xnet_set_xng_hook(x, on_xng, NULL);
    memset(&tr, 0, sizeof tr);
    tr.reach = reach;
    tr.relay_send = relay_send;
    xnet_udp_group_set_transport(&tr, x->sock);
    return MPLS_OK;
}

void mpls_xnet_group_stop(mpls_xnet *x)
{
    xnet_udp_group_set_transport(NULL, NULL);
    if (x)
        mpls_xnet_set_xng_hook(x, NULL, NULL);
    group_node = NULL;
    mpls_xnet_stop(x);
}
