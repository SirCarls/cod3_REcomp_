/* mpls_server.c: the standalone list server (master) and relay that anyone can run, on Linux and Windows.
 *
 *   mpls-server [--listen ADDR:PORT] [--key FILE] [--no-relay] [--max-sessions N] [--max-listings N]
 *               [--seconds N] [--stats-every N] [--print-key] [--ban-file FILE]
 *
 * --listen   default [::]:27950 (IPv6 and IPv4 on one socket; "0.0.0.0:27950" for IPv4 only)
 * --key      the server's secret key file (64 hex digits). Made on the first start (readable by its owner only on
 *            Linux). Players pin the server by its public key: the start-up line prints the setting to give them,
 *            "address:port#<public key>".
 * --seconds  stop after N seconds (tests); 0 = run until Ctrl-C / SIGTERM.
 * --ban-file one host key per line (64 hex digits, as the browser shows it); '#' lines, blank, short or non-hex lines
 *            are skipped. Operator only: nothing in the protocol bans. Re-read on SIGHUP (POSIX) and whenever the
 *            file's modification time changes (checked every 10 s, which also covers Windows). A banned key's
 *            handshake gets no answer at all, and its sessions and listings end at once.
 * It keeps no history and logs no game traffic: only the counters, every --stats-every seconds (default 60).
 * [mp-listserver] 2026-12-14. Project code, MIT. */
#include "mpls/mpls.h"
#include "mpls_sock.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>
#if !defined(_WIN32)
#include <fcntl.h>
#include <unistd.h>
#endif

static volatile sig_atomic_t stop_flag, reload_flag;
static void on_signal(int sig)
{
    (void)sig;
    stop_flag = 1;
}
#if !defined(_WIN32)
static void on_hup(int sig)
{
    (void)sig;
    reload_flag = 1;
}
#endif

/* The ban file's modification time (0 = missing), to notice a change without a signal. */
static long long file_mtime(const char *path)
{
#if defined(_WIN32)
    struct _stat64 st;
    return _stat64(path, &st) == 0 ? (long long)st.st_mtime : 0;
#else
    struct stat st;
    return stat(path, &st) == 0 ? (long long)st.st_mtime : 0;
#endif
}

/* Replace the node's bans with the file's. Lines are read into a fixed buffer; an overlong line is skipped whole. */
static void load_bans(mpls_node *node, const char *path)
{
    char line[256];
    uint8_t pk[MPLS_KEY_BYTES];
    int count = 0, skipped = 0, full = 0, overlong = 0;
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "mpls-server: can't read the ban file %s (bans unchanged)\n", path);
        return;
    }
    mpls_node_ban_clear(node);
    while (fgets(line, sizeof line, f)) {
        size_t len = strlen(line);
        if (len == sizeof line - 1 && line[len - 1] != '\n') {   /* the rest of a too-long line: skip it all */
            overlong = 1;
            continue;
        }
        if (overlong) {   /* the tail of the too-long line */
            overlong = 0;
            skipped++;
            continue;
        }
        if (mpls_ban_line_parse(line, len, pk) != 1) {
            if (len && line[0] != '#' && line[0] != '\n' && line[0] != '\r')
                skipped++;
            continue;
        }
        if (mpls_node_ban(node, pk) == MPLS_OK)
            count++;
        else
            full++;
    }
    fclose(f);
    fprintf(stderr, "mpls-server: %d banned key(s) from %s", mpls_node_ban_count(node), path);
    if (skipped)
        fprintf(stderr, ", %d line(s) skipped", skipped);
    if (full)
        fprintf(stderr, ", %d over the table's size", full);
    fprintf(stderr, "\n");
    (void)count;
}

static mpls_sock g_sock;
static void send_cb(void *user, const mpls_addr *to, const uint8_t *d, size_t n)
{
    (void)user;
    mpls_sock_send(&g_sock, to, d, n);
}
static void log_cb(void *user, const char *line)
{
    (void)user;
    fprintf(stderr, "%s\n", line);
}

static int load_or_make_key(const char *path, mpls_keypair *kp)
{
    char text[80];
    uint8_t sk[32];
    FILE *f = fopen(path, "rb");
    if (f) {
        size_t n = fread(text, 1, sizeof text - 1, f);
        fclose(f);
        text[n] = 0;
        while (n && (text[n - 1] == '\n' || text[n - 1] == '\r' || text[n - 1] == ' '))
            text[--n] = 0;
        if (mpls_key_from_text(text, sk) != MPLS_OK || mpls_keypair_from_secret(sk, kp) != MPLS_OK) {
            fprintf(stderr, "mpls-server: %s is not a key file (64 hex digits)\n", path);
            return -1;
        }
        return 0;
    }
    mpls_keypair_generate(kp);
    mpls_key_to_text(kp->sk, text, sizeof text);
#if defined(_WIN32)
    f = fopen(path, "wb");
#else
    {
        int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
        f = fd >= 0 ? fdopen(fd, "wb") : NULL;
    }
#endif
    if (!f) {
        fprintf(stderr, "mpls-server: can't write the new key file %s\n", path);
        return -1;
    }
    fprintf(f, "%s\n", text);
    fclose(f);
    fprintf(stderr, "mpls-server: made a new key in %s (keep it: players pin this server by it)\n", path);
    return 0;
}

static long arg_long(const char *v, long lo, long hi, const char *name)
{
    char *end;
    long x = strtol(v, &end, 10);
    if (*end || x < lo || x > hi) {
        fprintf(stderr, "mpls-server: %s must be %ld..%ld\n", name, lo, hi);
        exit(2);
    }
    return x;
}

int main(int argc, char **argv)
{
    const char *listen = "[::]:27950", *key_path = "mpls-server.key", *ban_path = NULL;
    long long ban_mtime = 0;
    uint64_t next_ban_check = 0;
    long seconds = 0, stats_every = 60;
    int relay = 1, print_key = 0, i;
    mpls_node_config cfg;
    mpls_addr bind_addr;
    mpls_node *node;
    char pk_text[80], addr_text[64];
    uint64_t start, next_stats;
    uint8_t buf[MPLS_MAX_DATAGRAM + 1];

    memset(&cfg, 0, sizeof cfg);
    mpls_limits_server_default(&cfg.limits);
    for (i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(a, "--no-relay")) relay = 0;
        else if (!strcmp(a, "--print-key")) print_key = 1;
        else if (!v) { fprintf(stderr, "mpls-server: %s needs a value (see the top of mpls_server.c)\n", a); return 2; }
        else if (!strcmp(a, "--listen")) listen = v, i++;
        else if (!strcmp(a, "--key")) key_path = v, i++;
        else if (!strcmp(a, "--ban-file")) ban_path = v, i++;
        else if (!strcmp(a, "--seconds")) seconds = arg_long(v, 0, 100000000, a), i++;
        else if (!strcmp(a, "--stats-every")) stats_every = arg_long(v, 1, 86400, a), i++;
        else if (!strcmp(a, "--max-sessions")) cfg.limits.max_sessions = (int)arg_long(v, 16, 1000000, a), i++;
        else if (!strcmp(a, "--max-listings")) cfg.limits.max_listings = (int)arg_long(v, 0, 1000000, a), i++;
        else { fprintf(stderr, "mpls-server: unknown option %s\n", a); return 2; }
    }
    if (mpls_init() != MPLS_OK || mpls_sock_startup() != 0) {
        fprintf(stderr, "mpls-server: can't start libsodium or sockets\n");
        return 1;
    }
    if (mpls_addr_parse(listen, MPLS_DEFAULT_PORT, &bind_addr) != MPLS_OK) {
        fprintf(stderr, "mpls-server: --listen %s is not an address\n", listen);
        return 2;
    }
    if (load_or_make_key(key_path, &cfg.identity) != 0)
        return 1;
    mpls_key_to_text(cfg.identity.pk, pk_text, sizeof pk_text);
    if (print_key) {
        printf("%s\n", pk_text);
        return 0;
    }
    if (mpls_sock_open(&g_sock, &bind_addr) != 0) {
        fprintf(stderr, "mpls-server: can't listen on %s\n", listen);
        return 1;
    }
    bind_addr.port = mpls_sock_port(&g_sock);
    mpls_addr_format(&bind_addr, addr_text, sizeof addr_text);
    cfg.roles = MPLS_ROLE_MASTER | (relay ? MPLS_ROLE_RELAY : 0);
    cfg.callbacks.send = send_cb;
    cfg.callbacks.on_log = log_cb;
    start = mpls_now_ms();
    node = mpls_node_create(&cfg, start);
    if (!node) {
        fprintf(stderr, "mpls-server: out of memory for these limits\n");
        return 1;
    }
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
#if !defined(_WIN32)
    signal(SIGHUP, on_hup);
#endif
    if (ban_path) {
        ban_mtime = file_mtime(ban_path);
        load_bans(node, ban_path);
        next_ban_check = start + 10000;
    }
    printf("mpls-server: listening on %s, relay %s. Players' setting: <this host's address>:%u#%s\n", addr_text,
           relay ? "on" : "off", bind_addr.port, pk_text);
    fflush(stdout);
    next_stats = start + (uint64_t)stats_every * 1000u;
    while (!stop_flag) {
        mpls_addr from;
        int n = mpls_sock_recv(&g_sock, buf, sizeof buf, &from, 50), burst = 0;
        uint64_t now = mpls_now_ms();
        while (n > 0 && burst++ < 256) {   /* a bounded batch, then the timers run */
            mpls_node_input(node, &from, buf, (size_t)n, now);
            n = mpls_sock_recv(&g_sock, buf, sizeof buf, &from, 0);
        }
        mpls_node_update(node, now);
        if (ban_path && (reload_flag || now >= next_ban_check)) {
            long long m = file_mtime(ban_path);
            if (reload_flag || (m && m != ban_mtime)) {
                ban_mtime = m;
                load_bans(node, ban_path);
            }
            reload_flag = 0;
            next_ban_check = now + 10000;
        }
        if (now >= next_stats) {
            mpls_stats st;
            mpls_node_stats(node, &st);
            printf("mpls-server: sessions %u listings %u relays %u | rx %llu tx %llu | dropped malformed %llu auth %llu "
                   "replay %llu rate %llu cookie %llu version %llu banned %llu | relayed %llu\n",
                   st.sessions, st.listings, st.relay_channels, (unsigned long long)st.rx_packets,
                   (unsigned long long)st.tx_packets, (unsigned long long)st.dropped_malformed,
                   (unsigned long long)st.dropped_auth, (unsigned long long)st.dropped_replay,
                   (unsigned long long)st.dropped_rate, (unsigned long long)st.dropped_cookie,
                   (unsigned long long)st.dropped_version, (unsigned long long)st.dropped_banned,
                   (unsigned long long)st.relayed_packets);
            fflush(stdout);
            next_stats = now + (uint64_t)stats_every * 1000u;
        }
        if (seconds && now - start >= (uint64_t)seconds * 1000u)
            break;
    }
    mpls_node_destroy(node);
    mpls_sock_close(&g_sock);
    printf("mpls-server: stopped\n");
    return 0;
}
