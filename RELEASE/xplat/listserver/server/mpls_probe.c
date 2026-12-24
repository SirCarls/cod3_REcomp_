/* mpls_probe.c: a command-line game client, for testing a list server without a game (and for the Linux <-> Windows
 * interop proof: a Linux probe against a Windows server under Wine and the other way round).
 *
 *   mpls-probe SERVER[#KEY] [--game cod3mp|bro|fh] [--host NAME --map MAP --mode MODE --game-port N]
 *              [--browse] [--seconds N]
 * --host lists a fake host for --seconds (it also answers status queries); --browse refreshes once and prints
 * every row and the final state. Exit code 0 when what was asked worked (browse: DONE).
 * [mp-listserver] 2026-12-14. Project code, MIT. */
#include "mpls/mpls.h"
#include "mpls_sock.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static mpls_sock g_sock;
static void send_cb(void *user, const mpls_addr *to, const uint8_t *d, size_t n)
{
    (void)user;
    mpls_sock_send(&g_sock, to, d, n);
}

int main(int argc, char **argv)
{
    const char *server = NULL, *host_name = NULL, *map = "mp_test", *mode = "dm", *game = "cod3mp";
    long seconds = 10, game_port = 3074;
    int browse = 0, i, rc = 0, state = MPLS_BROWSER_IDLE;
    mpls_node_config cfg;
    mpls_node *node;
    char host_part[128], *hash;
    uint8_t buf[MPLS_MAX_DATAGRAM + 1];
    uint64_t start;

    memset(&cfg, 0, sizeof cfg);
    for (i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : "";
        if (!strcmp(a, "--browse")) browse = 1;
        else if (!strcmp(a, "--host")) host_name = v, i++;
        else if (!strcmp(a, "--map")) map = v, i++;
        else if (!strcmp(a, "--mode")) mode = v, i++;
        else if (!strcmp(a, "--game")) game = v, i++;
        else if (!strcmp(a, "--game-port")) game_port = strtol(v, NULL, 10), i++;
        else if (!strcmp(a, "--seconds")) seconds = strtol(v, NULL, 10), i++;
        else if (!server) server = a;
        else { fprintf(stderr, "mpls-probe: unknown option %s\n", a); return 2; }
    }
    if (!server || seconds <= 0 || seconds > 3600 || game_port <= 0 || game_port > 65535) {
        fprintf(stderr, "usage: mpls-probe SERVER[#KEY] [--host NAME] [--browse] [--seconds N]\n");
        return 2;
    }
    if (mpls_init() != MPLS_OK || mpls_sock_startup() != 0)
        return 1;
    /* the address part may be a name: resolve it, then parse the setting's key part */
    snprintf(host_part, sizeof host_part, "%s", server);
    hash = strchr(host_part, '#');
    if (hash)
        *hash = 0;
    if (mpls_resolve(host_part, MPLS_DEFAULT_PORT, &cfg.server) != 0) {
        fprintf(stderr, "mpls-probe: can't resolve %s\n", host_part);
        return 2;
    }
    if (hash) {
        if (mpls_key_from_text(hash + 1, cfg.server_pk) != MPLS_OK) {
            fprintf(stderr, "mpls-probe: bad key after #\n");
            return 2;
        }
        cfg.server_pk_known = 1;
    }
    cfg.roles = MPLS_ROLE_CLIENT;
    cfg.game = mpls_game_from_name(game);
    mpls_limits_client_default(&cfg.limits);
    mpls_keypair_generate(&cfg.identity);
    cfg.callbacks.send = send_cb;
    if (mpls_sock_open(&g_sock, NULL) != 0)
        return 1;
    start = mpls_now_ms();
    node = mpls_node_create(&cfg, start);
    if (!node)
        return 1;
    if (host_name) {
        mpls_server_info info;
        memset(&info, 0, sizeof info);
        info.game_port = (uint16_t)game_port;
        info.protocol = 1;
        info.players = 1;
        info.max_players = 16;
        snprintf(info.name, sizeof info.name, "%s", host_name);
        snprintf(info.map, sizeof info.map, "%s", map);
        snprintf(info.mode, sizeof info.mode, "%s", mode);
        snprintf(info.build, sizeof info.build, "mpls-probe");
        mpls_node_host(node, &info, NULL, 0, 1);
    }
    if (browse)
        mpls_node_browser_refresh(node, cfg.game, 0, 0);
    for (;;) {
        mpls_addr from;
        uint64_t now;
        int n = mpls_sock_recv(&g_sock, buf, sizeof buf, &from, 20);
        now = mpls_now_ms();
        while (n > 0) {
            mpls_node_input(node, &from, buf, (size_t)n, now);
            n = mpls_sock_recv(&g_sock, buf, sizeof buf, &from, 0);
        }
        mpls_node_update(node, now);
        if (browse) {
            const char *reason;
            state = mpls_node_browser_state(node, NULL, &reason);
            if (state == MPLS_BROWSER_DONE || state == MPLS_BROWSER_FAILED) {
                static mpls_browser_entry rows[MPLS_MAX_BROWSER];
                int k, count = mpls_node_browser_list(node, rows, MPLS_MAX_BROWSER);
                for (k = 0; k < count; k++)
                    printf("ROW %s game=%s name=\"%s\" map=%s mode=%s players=%u/%u ping=%d status=%u\n",
                           rows[k].addr_text, mpls_game_name(rows[k].game), rows[k].info.name, rows[k].info.map,
                           rows[k].info.mode, rows[k].info.players, rows[k].info.max_players, rows[k].ping_ms,
                           rows[k].has_status);
                printf("BROWSE %s %s rows=%d\n", state == MPLS_BROWSER_DONE ? "DONE" : "FAILED", reason, count);
                rc = state == MPLS_BROWSER_DONE ? 0 : 1;
                browse = 0;
                if (!host_name)
                    break;
            }
        }
        if (now - start >= (uint64_t)seconds * 1000u) {
            if (browse) {
                printf("BROWSE TIMEOUT\n");
                rc = 1;
            }
            break;
        }
    }
    {
        mpls_stats st;
        mpls_node_stats(node, &st);
        printf("PROBE stats rx=%llu tx=%llu handshakes=%llu dropped_auth=%llu\n", (unsigned long long)st.rx_packets,
               (unsigned long long)st.tx_packets, (unsigned long long)st.handshakes,
               (unsigned long long)st.dropped_auth);
    }
    mpls_node_destroy(node);
    mpls_sock_close(&g_sock);
    return rc;
}
