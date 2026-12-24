/* [waw-decomp/bro1-native1] 2026-12-15 The multiplayer program's network, natively: what codmp_xboxf.xbe asks of XNet
 * and Winsock (its XNET section) is answered here over the project's shared UDP layer (xplat/xnet_udp.h: host
 * sockets, the LAN filter, groups, encryption). The game's own network code (Demonware's bdSocket and above) runs
 * unchanged and gets the same Winsock error numbers as on the console.
 *
 * Every function is a "typed" row of config/mp_only_rows.tsv: u arguments are numbers or guest addresses. Found by
 * the calls from the game's .text into XNET (proof/MP-PLAN.md): 0x000E2EA0-0x000E32B0 (bdSocket), 0x000D9250 (keys),
 * 0x000DC3E0 (addresses), 0x000E5E80 (connect), 0x0018A420 (start-up), 0x0018DF70 (the host's ping answer).
 *
 * The console's address record (XNADDR, 0x24 bytes): +0x00 LAN address, +0x04 internet address, +0x08 internet port,
 * +0x0A Ethernet address (6), +0x10 console identity (20). Peers compare whole records, so an address always gives the
 * same record here: the Ethernet address is made from the LAN address and the rest is 0.
 *
 * Settings (bro.toml [net] / environment): net.interface / BRO_NET_INTERFACE (the host address to use, else any),
 * net.lan_only / BRO_NET_LAN_ONLY (on), net.broadcast_peers / BRO_NET_BROADCAST_PEERS, net.port_offset /
 * BRO_NET_PORT_OFFSET (copies on one PC). BRO_NO_ONLINE doesn't apply: there is no emulated network to go back to. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <sodium.h>

#include "bro_settings.h"
#include "bro_xnet.h"
#include "../debug/bro_mp_trace.h"
#include "recomp_types.h"
#include "xplat/xnet_udp.h"

#define SOCKET_ERROR_X      0xFFFFFFFFu
#define WSA_NOT_SOCKET      10038u
#define WSA_FAULT           10014u
#define WSA_NO_PROTO_OPT    10042u
#define WSA_TYPE_NO_SUPPORT 10044u

#define AF_INET_X           2u
#define SOCK_DGRAM_X        2u
#define IPPROTO_UDP_X       17u
#define IPPROTO_VDP_X       254u        /* the console's voice and data protocol: the first 2 bytes are a length */
#define SOL_SOCKET_X        0xFFFFu
#define SO_BROADCAST_X      0x20u
#define FIONBIO_X           0x8004667Eu

#define XNADDR_BYTES        0x24u
#define XNKID_BYTES         8u
#define XNKEY_BYTES         16u
#define XNADDR_NONE         0x01u       /* XNetGetTitleXnAddr: no network */
#define XNADDR_ETHERNET     0x02u
#define XNADDR_DHCP         0x08u

#define LINK_UP             0x0Bu       /* active, 100 Mbit, full duplex */

#define MOST_SOCKETS        16          /* the game opens one for play and one for the system-link search */
#define MOST_KEYS           8
#define BIGGEST_DATAGRAM    2048u       /* bdSocket never hands over more; longer sizes are refused */

static xnet_udp_socket *sockets[MOST_SOCKETS];          /* a handle is its index + 1 */
static _Thread_local uint32_t last_error;               /* WSAGetLastError */
static struct { int used; uint8_t id[XNKID_BYTES]; } keys[MOST_KEYS];
static int layer_up;

/* ---- the layer ---------------------------------------------------------------------------------------------------- */

static int layer_start(void)
{
    xnet_udp_config config;
    int offset;

    if (layer_up)
        return 1;
    memset(&config, 0, sizeof config);
    config.interface_ip = bro_setting_text("net.interface", "BRO_NET_INTERFACE");
    config.lan_only = bro_setting_bool("net.lan_only", "BRO_NET_LAN_ONLY", 1);
    config.named_peers = bro_setting_text("net.broadcast_peers", "BRO_NET_BROADCAST_PEERS");
    offset = bro_setting_int("net.port_offset", "BRO_NET_PORT_OFFSET", 0);
    config.port_offset = (uint16_t)(offset < 0 || offset > 10000 ? 0 : offset);
    config.build_id = "bro-mp-1";
    layer_up = sodium_init() >= 0 && xnet_udp_startup(&config) == XNET_UDP_OK;
    if (!layer_up)
        fprintf(stderr, "[xnet] the network layer didn't start: multiplayer over the network is off\n");
    return layer_up;
}

void bro_xnet_frame(void)
{
    if (layer_up)
        xnet_udp_pump();
}

static uint32_t failed(int error)
{
    last_error = (uint32_t)error;
    return SOCKET_ERROR_X;
}

static xnet_udp_socket *socket_of(uint32_t handle)
{
    return handle >= 1u && handle <= MOST_SOCKETS ? sockets[handle - 1u] : NULL;
}

/* ---- start and stop ----------------------------------------------------------------------------------------------- */

uint32_t bro_xnet_startup(uint32_t params)
{
    (void)params;                       /* the console's buffer sizes; the host has its own */
    return layer_start() ? 0u : XNET_UDP_ENOTREADY;
}

/* The game stops and starts the network between its menus: its sockets and keys go, the layer stays (a group the player
 * joined lives across the menus). */
uint32_t bro_xnet_cleanup(void)
{
    for (int i = 0; i < MOST_SOCKETS; i++)
        if (sockets[i]) {
            xnet_udp_close(sockets[i]);
            sockets[i] = NULL;
        }
    memset(keys, 0, sizeof keys);
    return 0;
}

uint32_t bro_xnet_wsa_startup(uint32_t version, uint32_t wsa_data)
{
    if (wsa_data) {
        MEM16(wsa_data) = (uint16_t)version;
        MEM16(wsa_data + 2u) = 0x0202;
    }
    return layer_start() ? 0u : XNET_UDP_ENOTREADY;
}

uint32_t bro_xnet_wsa_cleanup(void)
{
    return 0;                           /* XNetCleanup, which the game calls next, closes the sockets */
}

uint32_t bro_xnet_last_error(void)
{
    return last_error;
}

uint32_t bro_xnet_link_status(void)
{
    return layer_start() && xnet_udp_link_up() ? LINK_UP : 0u;
}

/* ---- sockets ------------------------------------------------------------------------------------------------------ */

uint32_t bro_xnet_socket(uint32_t family, uint32_t type, uint32_t protocol)
{
    static uint32_t next_socket;
    int error;

    if (!layer_up)
        return failed(XNET_UDP_ENOTREADY);
    if (family != AF_INET_X || type != SOCK_DGRAM_X ||
        (protocol != 0 && protocol != IPPROTO_UDP_X && protocol != IPPROTO_VDP_X))
        return failed(WSA_TYPE_NO_SUPPORT);
    /* handles go round, so a closed one isn't given out again at once: the game's connection store keeps using its
     * handle after a failed bind, and then read another socket's datagrams */
    for (uint32_t k = 0, i = next_socket; k < MOST_SOCKETS; k++, i = (i + 1u) % MOST_SOCKETS)
        if (!sockets[i]) {
            error = xnet_udp_open(protocol == IPPROTO_VDP_X ? XNET_UDP_VDP_LE : XNET_UDP_PLAIN, &sockets[i]);
            if (error) {
                sockets[i] = NULL;
                return failed(error);
            }
            next_socket = (i + 1u) % MOST_SOCKETS;
            return i + 1u;
        }
    return failed(XNET_UDP_ENOBUFS);
}

uint32_t bro_xnet_closesocket(uint32_t handle)
{
    xnet_udp_socket *s = socket_of(handle);

    if (!s)
        return failed(WSA_NOT_SOCKET);
    sockets[handle - 1u] = NULL;
    xnet_udp_close(s);
    return 0;
}

uint32_t bro_xnet_ioctlsocket(uint32_t handle, uint32_t command, uint32_t value)
{
    xnet_udp_socket *s = socket_of(handle);
    int error;

    if (!s)
        return failed(WSA_NOT_SOCKET);
    if (command != FIONBIO_X || !value)
        return failed(XNET_UDP_EINVAL);
    error = xnet_udp_set_nonblocking(s, MEM32(value) != 0);
    return error ? failed(error) : 0u;
}

uint32_t bro_xnet_setsockopt(uint32_t handle, uint32_t level, uint32_t option, uint32_t value, uint32_t size)
{
    xnet_udp_socket *s = socket_of(handle);
    int error;

    if (!s)
        return failed(WSA_NOT_SOCKET);
    if (level != SOL_SOCKET_X || option != SO_BROADCAST_X)
        return failed(WSA_NO_PROTO_OPT);
    if (!value || !size)
        return failed(WSA_FAULT);
    error = xnet_udp_set_broadcast(s, MEM8(value) != 0);     /* the game passes one byte, whatever size says */
    return error ? failed(error) : 0u;
}

/* sockaddr_in: family at +0, port at +2 and address at +4, both in network order */
static int read_sockaddr(uint32_t at, uint32_t size, xnet_udp_addr *out)
{
    if (!at || size < 16u || MEM16(at) != AF_INET_X)
        return 0;
    out->port = (uint16_t)(MEM8(at + 2u) << 8 | MEM8(at + 3u));
    out->ip = MEM32(at + 4u);
    return 1;
}

uint32_t bro_xnet_bind(uint32_t handle, uint32_t address, uint32_t size)
{
    xnet_udp_socket *s = socket_of(handle);
    xnet_udp_addr to;
    int error;

    if (!s)
        return failed(WSA_NOT_SOCKET);
    if (!read_sockaddr(address, size, &to))
        return failed(WSA_FAULT);
    error = xnet_udp_bind(s, to.port);
    if (bro_mp_net_log())
        fprintf(stderr, "[xnet] socket %u bound to port %u, error %d\n", handle, to.port, error);
    return error ? failed(error) : 0u;
}

/* BRO_NET_LOG: one line a datagram, the first 2000 of them; the first bytes say which message it is */
static void log_datagram(const char *what, uint32_t handle, uint32_t data, uint32_t size, const xnet_udp_addr *other,
                         int error)
{
    static int lines;

    if (lines >= 2000)
        return;
    lines++;
    fprintf(stderr, "[xnet] socket %u %s %u bytes, %u.%u.%u.%u:%u, error %d:", handle, what, size, other->ip & 255u,
            other->ip >> 8 & 255u, other->ip >> 16 & 255u, other->ip >> 24, other->port, error);
    for (uint32_t i = 0; i < size && i < 20u; i++)
        fprintf(stderr, " %02X", MEM8(data + i));
    fputc('\n', stderr);
}

uint32_t bro_xnet_sendto(uint32_t handle, uint32_t data, uint32_t size, uint32_t flags, uint32_t address,
                         uint32_t address_size)
{
    static uint32_t biggest;
    xnet_udp_socket *s = socket_of(handle);
    xnet_udp_addr to;
    int error;

    (void)flags;
    if (!s)
        return failed(WSA_NOT_SOCKET);
    if (!data || !read_sockaddr(address, address_size, &to))
        return failed(WSA_FAULT);
    if (size > BIGGEST_DATAGRAM)
        return failed(XNET_UDP_EMSGSIZE);
    if (size > biggest) {
        biggest = size;
        fprintf(stderr, "[xnet] biggest datagram sent so far: %u bytes\n", size);
    }
    error = xnet_udp_send(s, (const void *)XBOX_PTR(data), size, &to);
    if (bro_mp_net_log())
        log_datagram("sent", handle, data, size, &to, error);
    return error ? failed(error) : size;
}

uint32_t bro_xnet_recvfrom(uint32_t handle, uint32_t data, uint32_t size, uint32_t flags, uint32_t address,
                           uint32_t address_size)
{
    xnet_udp_socket *s = socket_of(handle);
    xnet_udp_addr from;
    int got;

    (void)flags;
    if (!s)
        return failed(WSA_NOT_SOCKET);
    if (!data || (int32_t)size <= 0)
        return failed(WSA_FAULT);
    memset(&from, 0, sizeof from);
    got = xnet_udp_recv(s, (void *)XBOX_PTR(data), size, &from, 0);
    if (got < 0)
        return failed(-got);
    if (bro_mp_net_log())
        log_datagram("got", handle, data, (uint32_t)got, &from, 0);
    if (address && address_size && MEM32(address_size) >= 16u) {
        MEM32(address) = AF_INET_X;
        MEM8(address + 2u) = (uint8_t)(from.port >> 8);
        MEM8(address + 3u) = (uint8_t)from.port;
        MEM32(address + 4u) = from.ip;
        MEM32(address + 8u) = 0;
        MEM32(address + 12u) = 0;
        MEM32(address_size) = 16u;
    }
    return (uint32_t)got;
}

/* ---- session keys: names for a session on this layer (the layer filters and encrypts on its own) ------------------- */

uint32_t bro_xnet_random(uint32_t out, uint32_t size)
{
    if (!layer_start())
        return XNET_UDP_ENOTREADY;
    if (out && size)
        randombytes_buf((void *)XBOX_PTR(out), size);
    return 0;
}

uint32_t bro_xnet_create_key(uint32_t id, uint32_t key)
{
    if (!layer_start())
        return XNET_UDP_ENOTREADY;
    randombytes_buf((void *)XBOX_PTR(id), XNKID_BYTES);
    randombytes_buf((void *)XBOX_PTR(key), XNKEY_BYTES);
    MEM8(id) &= 0x0F;                   /* the top bits 0: a system-link session */
    return 0;
}

static int key_slot(uint32_t id)
{
    for (int i = 0; i < MOST_KEYS; i++)
        if (keys[i].used && memcmp(keys[i].id, (const void *)XBOX_PTR(id), XNKID_BYTES) == 0)
            return i;
    return -1;
}

uint32_t bro_xnet_register_key(uint32_t id, uint32_t key)
{
    (void)key;
    if (key_slot(id) >= 0)
        return 0;
    for (int i = 0; i < MOST_KEYS; i++)
        if (!keys[i].used) {
            keys[i].used = 1;
            memcpy(keys[i].id, (const void *)XBOX_PTR(id), XNKID_BYTES);
            return 0;
        }
    return XNET_UDP_ENOBUFS;
}

uint32_t bro_xnet_unregister_key(uint32_t id)
{
    int slot = key_slot(id);

    if (slot < 0)
        return XNET_UDP_EINVAL;
    keys[slot].used = 0;
    return 0;
}

/* ---- addresses ---------------------------------------------------------------------------------------------------- */

static void write_xnaddr(uint32_t at, uint32_t ip)
{
    memset((void *)XBOX_PTR(at), 0, XNADDR_BYTES);
    MEM32(at) = ip;
    MEM8(at + 0x0Au) = 0x02;            /* a locally administered Ethernet address */
    MEM8(at + 0x0Bu) = 0x42;
    MEM32(at + 0x0Cu) = ip;
}

uint32_t bro_xnet_get_title_xnaddr(uint32_t out)
{
    xnet_udp_addr here;

    if (!layer_start() || xnet_udp_local_addr(&here) != XNET_UDP_OK) {
        memset((void *)XBOX_PTR(out), 0, XNADDR_BYTES);
        return XNADDR_NONE;
    }
    write_xnaddr(out, here.ip);
    return XNADDR_ETHERNET | XNADDR_DHCP;
}

uint32_t bro_xnet_xnaddr_to_inaddr(uint32_t xnaddr, uint32_t id, uint32_t out)
{
    (void)id;
    if (!MEM32(xnaddr))
        return XNET_UDP_EINVAL;
    MEM32(out) = MEM32(xnaddr);
    return 0;
}

uint32_t bro_xnet_inaddr_to_xnaddr(uint32_t ip, uint32_t xnaddr, uint32_t id)
{
    if (!ip || ip == 0xFFFFFFFFu)
        return XNET_UDP_EINVAL;
    if (xnaddr)
        write_xnaddr(xnaddr, ip);
    if (id) {
        memset((void *)XBOX_PTR(id), 0, XNKID_BYTES);
        for (int i = 0; i < MOST_KEYS; i++)
            if (keys[i].used) {
                memcpy((void *)XBOX_PTR(id), keys[i].id, XNKID_BYTES);
                break;
            }
    }
    return 0;
}

/* XNetTsAddrToInAddr: a server of the console maker's online service, which this game no longer has */
uint32_t bro_xnet_tsaddr_to_inaddr(uint32_t tsaddr, uint32_t service, uint32_t id, uint32_t out)
{
    (void)tsaddr;
    (void)service;
    (void)id;
    (void)out;
    return XNET_UDP_ENOTREADY;
}

uint32_t bro_xnet_inaddr_to_string(uint32_t ip, uint32_t out, uint32_t size)
{
    char text[16];
    int n = snprintf(text, sizeof text, "%u.%u.%u.%u", ip & 255u, ip >> 8 & 255u, ip >> 16 & 255u, ip >> 24);

    if (!out || (uint32_t)n >= size)
        return XNET_UDP_EMSGSIZE;
    memcpy((void *)XBOX_PTR(out), text, (size_t)n + 1u);
    return 0;
}

uint32_t bro_xnet_unregister_inaddr(uint32_t ip)
{
    (void)ip;                           /* addresses aren't handed out here, so there is none to give back */
    return 0;
}

uint32_t bro_xnet_connect(uint32_t ip)
{
    xnet_udp_addr peer = { ip, 0 };

    return layer_up ? (uint32_t)xnet_udp_connect(&peer) : XNET_UDP_ENOTREADY;
}

uint32_t bro_xnet_connect_status(uint32_t ip)
{
    xnet_udp_addr peer = { ip, 0 };     /* XNET_UDP_CONN_* are the console's numbers */

    return layer_up ? (uint32_t)xnet_udp_connect_status(&peer) : (uint32_t)XNET_UDP_CONN_LOST;
}

/* ---- the online service's ping probes: hosting may offer an answer (nobody asks), looking one up fails ------------- */

uint32_t bro_xnet_qos_listen(uint32_t id, uint32_t data, uint32_t size, uint32_t bits_per_second, uint32_t flags)
{
    (void)id;
    (void)data;
    (void)size;
    (void)bits_per_second;
    (void)flags;
    return 0;
}

/* 12 arguments; the last is where the result's address goes */
uint32_t bro_xnet_qos_lookup(uint32_t out)
{
    if (out)
        MEM32(out) = 0;
    return XNET_UDP_ENOTREADY;
}

uint32_t bro_xnet_qos_release(uint32_t result)
{
    (void)result;
    return 0;
}
