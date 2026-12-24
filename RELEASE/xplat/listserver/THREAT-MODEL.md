# MPLS threat model

The list server, the browser and the status queries all face the open internet. Old Call of Duty games are known for
remote code execution and client crashes from crafted packets, so here **every byte from the network is hostile**. This
file covers who attacks, what they want, what stops them, and what is left. The wire spec is `PROTOCOL.md`.

## 1. Assets

| Asset | Why it matters |
|---|---|
| A player's process (game client or host) | Memory corruption from a packet = code execution on the player's PC. The most important asset. |
| The list server process | A crash or takeover kills the list for every game, or turns it into an attack tool. |
| The integrity of the list and the status | Fake rows, wrong player counts and wrong maps mislead players or lure them to an attacker's server. |
| Other internet hosts | The server or the clients must not become a flood or reflection amplifier against third parties. |
| Players' IP addresses | A host's address is necessarily public to people who want to join it. Nothing else should leak. |
| Keys | The server's static key (its identity) and each game's static key (its listing). |

## 2. Attackers

1. **Malicious game server (host).** Lists itself honestly or not, and answers our GETSTATUS with anything it likes.
2. **Malicious or compromised list server.** Has the master key, or is a server the player was tricked into using. It
   sends any list page, INTRODUCE or relay data.
3. **Off-path spoofer.** Sends packets with forged source addresses. It can't see the replies.
4. **Flooder.** Sends a lot of traffic from one address or many, to exhaust the server's or a client's memory, CPU or
   bandwidth, or to bounce traffic at a victim.
5. **On-path observer** (shared Wi-Fi, ISP). Reads and changes packets in flight.

## 3. Mitigations

### 3.1 Parsing: no packet can corrupt memory (all attackers)

- One bounds-checked reader in `mpls_wire.c` decodes every field. Every read checks the remaining length first and
  sets a sticky "bad" flag, and the message is refused whole when it is set. Nothing truncates and continues.
- Every count, length and size from the wire is checked against a fixed maximum before use:
  - text: 64 bytes (32 for build and player names);
  - list items: at most 24 per page; players: at most 32;
  - relay payload: 1..1100 bytes; datagrams: 1200 bytes.
- Results go into fixed-size structs. There is no offset from the wire, no pointer arithmetic on wire values, and no
  recursion.
- No allocation sized from the wire. The browser's 2048 rows are allocated once, on the first refresh. Server tables
  are sized at start from `mpls_limits`.
- Text must be valid, already-clean UTF-8. These are refused: NULs, C0/C1 controls, DEL, soft hyphen, zero-width
  characters and bidi overrides or isolates. That stops name spoofing and terminal or log injection.
- Wire text never reaches a format string. The library logs fixed strings only, and the build uses
  `-Wformat-nonliteral -Wformat=2` with no warnings.
- Exact sizes for fixed packets (HELLO 96, CHALLENGE 68, PUNCH 40, VERSION 10). Trailing bytes are a refusal.
- **Proof:**
  - **Fuzzing.** Eight fuzz targets cover every decoder and every dispatch path: message decode/re-encode, the
    address, setting and key parsers, server input, client input, server dispatch, client dispatch, status dispatch,
    and text cleaning.
    - They run under libFuzzer with ASan and UBSan, and as a standalone driver natively on Linux and as the Windows
      .exe under Wine.
    - The corpus is kept.
    - Results are in `<work>/mp-listserver/SUMMARY.md`.
  - **Unit tests.** They refuse every prefix of every valid message and every single-byte change to sealed packets.

### 3.2 Authenticity: who said what (malicious server, spoofer, on-path)

- **The list server is authenticated by a pinned X25519 static key.**
  - The setting `host:port#key` pins it. Without a key, the first key seen is shown to `on_server_key` and stored
    (trust on first use).
  - After that, a different key fails the refresh with "list server key changed" (`MPLS_EKEY`). It is never accepted
    silently.
- **Every list page and every status reply arrives inside an AEAD session.**
  - The session is bound to that key (Noise-IK-like: DH(ce, ss) and DH(cs, ss) feed the keys). Only the holder of the
    pinned private key can produce a page the client will accept.
  - The brief asked for Ed25519-signed master responses. The authenticated session gives the same guarantee for a live
    client: a forged or altered page fails the Poly1305 tag. It also covers every message, not only the list.
  - What signing would add is pages that stay verifiable after being forwarded through a third party. MPLS has no such
    path, because the list is always fetched directly from the master. If a mirror or cache is ever added, that is the
    time to add Ed25519 signatures over each page.
- **A host's status is authenticated to the host's own key**, the one the list gave for that row. A STATUS from anyone
  else fails its session.
- **Replay** is stopped by per-direction counters and a 1024-packet window. A session is fixed to one address and port,
  so a spoofer who learns an index can't use it.
- **On-path observers** see addresses, sizes and timing, but not contents. They can drop packets, which is a denial of
  service only.

### 3.3 Amplification and spoofing (spoofer, flooder)

- **No unauthenticated reply is larger than its request.** HELLO must be padded to 96 bytes; the reply is 68 (or 10).
- **No state before a cookie.** A HELLO costs the server one keyed BLAKE2b and nothing more.
  - INIT must carry a cookie bound to the source address, ce_pub and a 30 s epoch. Only then does the server do DH or
    take a session slot.
  - So a spoofer can't make the server hold memory, do expensive work, or send large replies to a victim.
- **Hosts that aren't hosting answer nobody.** A client that is only browsing drops every HELLO.
- **A malicious master can't aim our status queries at a victim.** A list carries at most 16 rows per address. When the
  master's address is global, private, loopback and link-local addresses are refused. Each row gets at most 4 HELLOs of
  96 bytes. So 2048 rows can make a client send at most about 786 KB, spread over many addresses.
- **NAT punching** needs an INTRODUCE from the authenticated master. PUNCH packets carry a random 16-byte token,
  compared in constant time, used once, valid 5 s. Four 40-byte punches are all an introduction can cause.

### 3.4 Exhaustion (flooder)

- Per source (IPv4 /32, IPv6 /64): 30 packets/s with a 2 s burst, 64 sessions and 16 listings. GETSERVERS costs 3 tokens.
- In total: 16384 sessions, 16384 listings and 2000 handshakes/s. Above that the server sends ERROR FULL or RATE, or
  drops.
- Relay: 4 channels per session, 4096 in total, 64 KiB/s per channel. A channel opens only when both ends asked for each
  other by key, so the relay can't be pointed at a third party.
- Everything expires: listings 45 s without a heartbeat, sessions 90 s idle, relay channels 30 s idle, cookies 60 s,
  punch tokens 5 s.
- Client: 32 status queries in flight, 8 pending punches, and a fixed 2048-row table. A master that sends more rows
  than that fills the table and the rest are dropped. Ten thousand fake pages can't make the client allocate.

### 3.4a Bans and per-key limits (malicious host, flooder)

- **Bans are operator only.** `mpls-server --ban-file` lists host keys, one per line as 64 hex digits; `#` lines and
  short or non-hex lines are skipped. The file is re-read on SIGHUP and whenever its modification time changes (every
  10 s, so Windows is covered too).
  - **When the check runs:** right after an INIT authenticates. A banned key gets no answer at all (no ACCEPT, no
    ERROR), so a forged packet can't probe the list or cause a lookup.
  - **What a ban does:** it ends the key's open sessions, listings and relay channels at once.
  - **What can't ban:** nothing in the protocol can ban or unban.
  - **Size:** the table is fixed (65536 keys) and searched by binary search.
- **Per-key limits:** one listing per (key, game), where a newer session replaces the older one, and at most 4 listings
  per key. A key can't flood the list from many addresses.
- **Paging:** the cursor is the full 32-byte key. Two hosts whose keys share a prefix can't hide each other from
  paging.
- **A player's own block list:** on a game client the same table hides a host from the browser, and nothing is sent to
  it. That covers hosts found by key and hosts asked by address, whose key shows in the CHALLENGE.
- **IP-based abuse** is covered by the per-address caps (3.4). Bans are by key only, because an address changes and is
  shared.

### 3.5 Lies a malicious server can still tell, and their limits

- **A malicious host** can lie in its own STATUS: name, player count, map. That only affects its own row. Players, map
  and text are bounded and cleaned. The ping is measured by the client, never taken from the packet.
- **A malicious master** can:
  - list hosts that don't exist (they get 4 HELLOs each and then show with ping −1, no status);
  - hide hosts;
  - give a host's info wrongly until that host's own STATUS replaces it.

  It cannot:
  - impersonate a host's status (that is authenticated to the host's key);
  - make the client parse anything outside the bounds above;
  - steer the client's traffic beyond 3.3's limits.

## 4. The LAN path

LAN discovery is BRO's `xnet_udp` layer (`xplat/src/xnet_udp_lan.c` and `xnet_udp.c`), which the list client consumes
through `xnet_udp_lan_list` and `mpls_xnet_row_to_server`. I read it on 2026-12-15 and did not edit it. What it does:

- Same strict rules as MPLS. A u8-length text is refused unless already clean; trailing bytes are refused; a datagram
  larger than 512 bytes is dropped whole (`MSG_TRUNC` on Linux, `WSAEMSGSIZE` on Windows); non-IPv4 senders are
  dropped.
- The join address is taken from the socket and the port from the packet (port 0 refused).
- Per-sender reply limit of 4/s, 256 senders tracked. A host answers a query only for its own game and with its own
  nonce. Each reply is smaller than about 280 bytes against a query of 11 or more, so amplification is ≤ 25× on the LAN
  only. Broadcast is never routed, and the allow filter (`allowed()`) runs before any parse.
- The VDP game path in `xnet_udp.c` passes datagrams through and leaves the 2-byte length to the game. That length must
  be checked in the game's socket body (FH: `cXboxSocket`; see SUMMARY.md, "FH integration").

Low-risk notes for the BRO lane (reported, not changed):
1. The LAN list (`upsert_server`) has no per-address cap. One LAN machine that sees a query's nonce can answer with many
   ports from one address and push real rows out of the oldest slots. The impact is LAN-only list spam. A cap of a few
   rows per address would end it.
2. The LAN reply amplification (≤ 25×) is bounded by the 4/s per-sender limit and by broadcast never crossing a router.
   Padding the query to the reply's size would make it 1:1.

### 4a. The shared socket (BRO group frames)

The layer's group frames ("XNG", up to 1400 bytes) share the game's list socket, so an MPLS punch opens the NAT
mapping they use. `mpls_xnet_pump` handles each datagram in this order:
1. It drops a datagram over 1400 bytes whole.
2. It checks the magic before any parse: the first byte, 'M' or 'X', decides.
3. "MPLS" goes to the node, which has its own 1200 cap and rate limit. "XNG" goes to the group hook, which has the
   layer's own flood limit, so game traffic never uses up MPLS's limit.
4. Anything else is counted and dropped.

**An introduction admits nobody.** Anyone can ask the list server to introduce them to a host. So the adapter never
opens the game's traffic filter for a punched address (an earlier `xnet_udp_admit(peer, 60)` there was removed on
2026-12-15, from the BRO lane's review). The group bridge (`mpls_xnet_group.c`) hands the punch to the group code with
the peer's key. That code binds it only to a member expected to have that key, and uses the address only after a
sealed frame from it opens. Relay channels and their bytes go to the group code only, never to the game.
`tests/mpls_xnet_test.c` checks all of this.

Relayed XNG frames must be ≤ 1100 bytes: `mpls_node_relay_send` returns `MPLS_ESIZE` and never splits.
Details: `<work>/mp-listserver/BRO-INTEGRATION.md`.

## 5. Residual risks

1. **Trust on first use.** With no key in the setting, whoever answers first for that address becomes the trusted
   server. Mitigation (to do when a public server exists): release builds ship that server's key in the default setting,
   so TOFU applies only to servers a player types in.
2. **The first message of a handshake has no forward secrecy** (Noise IK's known property). INIT's first message is
   sealed under keys from the initiator's ephemeral key and the server's static key. Someone who later steals the
   server's private key can read old GETSERVERS and GETSTATUS requests, which are not secret anyway. Everything after
   ACCEPT has forward secrecy.
3. **A host's public address is visible** to the list server and to every browser, which is necessary to join it.
   Players who want to hide it can host through the relay.
4. **A malicious master can list fake or hide real hosts** (3.5). Pinning the official key is the defense. Running
   your own master is a supported option.
5. **Denial of service by volume** (saturating the link) is outside what a protocol can stop. The limits only keep the
   server from amplifying it or falling over.
6. **The shared `xnet_udp` layer is IPv4-only today.** In-game hosting and joining are IPv4 until it grows IPv6. MPLS
   itself and `mpls-server` are dual-stack.
7. **Under Wine, binding a socket to one loopback address (127.0.0.x) listens on every address.** It is a test-only
   quirk and does not affect real deployments, which bind `[::]` or `0.0.0.0`.
8. **The cookie secret lives in memory only.** A server restart invalidates outstanding cookies, and clients just
   redo the HELLO.
