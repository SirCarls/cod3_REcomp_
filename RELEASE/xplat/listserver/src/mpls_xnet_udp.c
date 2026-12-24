/* mpls_xnet_udp.c: MPLS on the shared UDP layer's hooks (mpls_xnet_udp.h). [mp-listserver] 2026-12-14. MIT. */
#include "mpls/mpls_xnet_udp.h"

#include <string.h>

static void x_send(void *user, const mpls_addr *to, const uint8_t *data, size_t size)
{
    mpls_xnet *x = (mpls_xnet *)user;
    xnet_udp_addr a;
    if (to->family != 4)
        return;   /* the shared layer is IPv4 today */
    memcpy(&a.ip, to->ip, 4);   /* network order in, network order out */
    a.port = to->port;
    xnet_udp_send(x->sock, data, size, &a);
}

static void x_punched(void *user, const mpls_addr *peer, const uint8_t pk[MPLS_KEY_BYTES])
{
    mpls_xnet *x = (mpls_xnet *)user;
    /* Never admitted here: anyone can ask the list server for an introduction, so a punch proves only that the peer
     * wanted to reach us, not who it is. The group code binds a punched address to a member only when its key is the
     * one that member is expected to have, and uses it only after a sealed frame from it opens (mpls_xnet_group.c,
     * xnet_udp_group_punched). [mp-listserver] 2026-12-15, from the BRO lane's review. */
    x->punched_seen++;
    if (x->user_callbacks.on_punched)
        x->user_callbacks.on_punched(x->user_callbacks.user, peer, pk);
}

static void x_row(void *user, const mpls_browser_entry *row)
{
    mpls_xnet *x = (mpls_xnet *)user;
    if (x->report_rows) {
        xnet_udp_server s;
        if (mpls_xnet_row_to_server(row, &s))
            xnet_udp_lan_report(&s);
    }
    if (x->user_callbacks.on_browser_entry)
        x->user_callbacks.on_browser_entry(x->user_callbacks.user, row);
}

/* the rest go straight to the game's own callbacks */
static void x_key(void *u, const mpls_addr *a, const uint8_t pk[32])
{
    mpls_xnet *x = (mpls_xnet *)u;
    if (x->user_callbacks.on_server_key)
        x->user_callbacks.on_server_key(x->user_callbacks.user, a, pk);
}
static void x_relay_open(void *u, uint32_t c, const uint8_t pk[32])
{
    mpls_xnet *x = (mpls_xnet *)u;
    if (x->user_callbacks.on_relay_open)
        x->user_callbacks.on_relay_open(x->user_callbacks.user, c, pk);
}
static void x_relay_data(void *u, uint32_t c, const uint8_t *d, size_t n)
{
    mpls_xnet *x = (mpls_xnet *)u;
    if (x->user_callbacks.on_relay_data)
        x->user_callbacks.on_relay_data(x->user_callbacks.user, c, d, n);
}
static void x_relay_closed(void *u, uint32_t c)
{
    mpls_xnet *x = (mpls_xnet *)u;
    if (x->user_callbacks.on_relay_closed)
        x->user_callbacks.on_relay_closed(x->user_callbacks.user, c);
}
static void x_log(void *u, const char *line)
{
    mpls_xnet *x = (mpls_xnet *)u;
    if (x->user_callbacks.on_log)
        x->user_callbacks.on_log(x->user_callbacks.user, line);
}

int mpls_xnet_start(mpls_xnet *x, const mpls_node_config *config, int report_rows)
{
    mpls_node_config c;
    int r;
    if (!x || !config)
        return MPLS_EINVAL;
    memset(x, 0, sizeof *x);
    x->user_callbacks = config->callbacks;
    x->report_rows = report_rows;
    r = xnet_udp_host_open(0, &x->sock);
    if (r != XNET_UDP_OK)
        return -r;
    c = *config;
    c.callbacks.user = x;
    c.callbacks.send = x_send;
    c.callbacks.on_server_key = x_key;
    c.callbacks.on_browser_entry = x_row;
    c.callbacks.on_punched = x_punched;
    c.callbacks.on_relay_open = x_relay_open;
    c.callbacks.on_relay_data = x_relay_data;
    c.callbacks.on_relay_closed = x_relay_closed;
    c.callbacks.on_log = x_log;
    x->node = mpls_node_create(&c, mpls_now_ms());
    if (!x->node) {
        xnet_udp_close(x->sock);
        x->sock = NULL;
        return MPLS_ENOMEM;
    }
    if (config->server.family == 4) {
        xnet_udp_addr a;
        memcpy(&a.ip, config->server.ip, 4);
        a.port = config->server.port;
        xnet_udp_admit(&a, 0);
    }
    return MPLS_OK;
}

void mpls_xnet_pump(mpls_xnet *x)
{
    uint8_t buf[1400 + 1];   /* XNG frames are up to 1400 (XNET_CRYPTO_MAX_PACKET); one byte over so nothing is cut */
    int n, budget = 256;
    if (!x || !x->node)
        return;
    while (budget-- > 0) {
        xnet_udp_addr from;
        mpls_addr a;
        n = xnet_udp_recv(x->sock, buf, sizeof buf, &from, 0);
        if (n <= 0)
            break;
        if ((size_t)n > 1400) {
            x->dropped_unknown++;
            continue;   /* never cut: dropped whole */
        }
        /* the magic decides who parses it, before anything else reads a byte: 'M' and 'X' differ in the first byte */
        if (n >= 4 && !memcmp(buf, "MPLS", 4)) {
            mpls_addr_from_ipv4(from.ip, from.port, &a);
            mpls_node_input(x->node, &a, buf, (size_t)n, mpls_now_ms());   /* refuses > 1200 itself */
        } else if (n >= 3 && !memcmp(buf, "XNG", 3) && x->on_xng) {
            x->on_xng(x->xng_user, &from, buf, (size_t)n);
        } else {
            x->dropped_unknown++;
        }
    }
    mpls_node_update(x->node, mpls_now_ms());
}

void mpls_xnet_stop(mpls_xnet *x)
{
    if (!x)
        return;
    mpls_node_destroy(x->node);
    if (x->sock)
        xnet_udp_close(x->sock);
    memset(x, 0, sizeof *x);
}

void mpls_xnet_set_xng_hook(mpls_xnet *x, void (*on_xng)(void *user, const xnet_udp_addr *from, const uint8_t *data,
                                                         size_t size), void *user)
{
    if (!x)
        return;
    x->on_xng = on_xng;
    x->xng_user = user;
}

int mpls_xnet_row_to_server(const mpls_browser_entry *row, xnet_udp_server *s)
{
    char text[24];
    if (!row || !s || row->addr.family != 4)
        return 0;
    memset(s, 0, sizeof *s);
    memcpy(&s->addr.ip, row->addr.ip, 4);
    s->addr.port = row->info.game_port;
    {
        mpls_addr g = row->addr;
        g.port = row->info.game_port;
        mpls_addr_format(&g, text, sizeof text);
    }
    memcpy(s->addr_text, text, sizeof s->addr_text - 1);
    /* the rows are clean already (the decoder refused anything else); the shared layer's fields are shorter, so
     * cut them between characters with its own cleaner */
    xnet_udp_clean_text(mpls_game_name(row->game), strlen(mpls_game_name(row->game)), s->game, sizeof s->game,
                        sizeof s->game - 1);
    xnet_udp_clean_text(row->info.name, strlen(row->info.name), s->name, sizeof s->name, sizeof s->name - 1);
    xnet_udp_clean_text(row->info.map, strlen(row->info.map), s->map, sizeof s->map, sizeof s->map - 1);
    xnet_udp_clean_text(row->info.mode, strlen(row->info.mode), s->mode, sizeof s->mode, sizeof s->mode - 1);
    s->players = row->info.players;
    s->max_players = row->info.max_players;
    s->password = (row->info.flags & MPLS_SERVER_PASSWORD) ? 1 : 0;
    s->modded = (row->info.flags & MPLS_SERVER_MODDED) ? 1 : 0;
    s->lan = 0;
    s->protocol = (uint16_t)row->info.protocol;
    s->ping_ms = row->ping_ms;
    s->seen_ms = row->seen_ms;
    return 1;
}
