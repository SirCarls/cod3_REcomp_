# MPLS: the shared multiplayer list-server protocol, version 1

One internet server list for every game in the project (CoD3, Big Red One, Finest Hour, and later World at War,
CoD2, CoD4, Black Ops, United Offensive, codclassic). This file is the wire spec; `THREAT-MODEL.md` says why it is
shaped this way. The code is `include/mpls/mpls.h`, `src/mpls_wire.c` (all encoding and decoding) and
`src/mpls_node.c` (sessions, the master, the relay, the client). Project code, MIT. Crypto is libsodium.

## 1. Roles and ports

| Role | What it does |
|---|---|
| master | keeps the list of hosts, answers `GETSERVERS`, introduces a browser to a host for NAT punching |
| relay | forwards game datagrams between two of its sessions when a direct path can't be made |
| client | a game: may host (sends `HEARTBEAT`, answers `GETSTATUS`) and may browse |

`mpls-server` is master + relay in one process (`--no-relay` turns relaying off). Its UDP port is **27950** unless
the setting names another. A game's list traffic uses its own UDP socket, which is separate from the game port. The
game port is `xnet_udp_game_port()` and is announced in `HEARTBEAT.game_port`. Joining a game never goes through this
protocol: the browser hands the row's address and game port to `xnet_udp_join`.

## 2. General rules

- UDP only. Every datagram is **at most 1200 bytes**, which fits the 1280-byte IPv6 minimum MTU with the IP and UDP
  headers. A bigger one is dropped whole.
- **Every number is big-endian** and is written and read byte by byte. No C struct is ever copied to or from the
  wire, so there is no packing and no padding.
- Every field has a fixed maximum. A message that breaks any rule is **refused whole**: never truncated, repaired
  or partly used. Trailing bytes after the last field are a refusal too.
- **Text** is a u8 length followed by that many bytes of UTF-8. The limits are: names, maps and modes 64 bytes;
  `build` 32; player names 32. The decoder refuses text that is not already clean:
  - bad, overlong or surrogate UTF-8;
  - a NUL;
  - a C0 or C1 control or DEL;
  - invisible or direction characters (U+00AD, U+200B..U+200F, U+202A..U+202E, U+2060..U+2069, U+FEFF).

  Encoders clean the text and cut it between characters on the way out.
- **Addresses** are u8 family (4 or 6), then the 4 or 16 address bytes, then a u16 port. Any other family, and port 0,
  are refused. The address of whoever sent a datagram is always taken from the socket, never from the packet.
- **Time** comes from a monotonic millisecond clock (`mpls_now_ms`). Every timer is a deadline in milliseconds, so
  nothing depends on the frame rate or on how often `mpls_node_update` is called. The tests run the same scenario at
  5, 16, 33, 50 and 250 ms steps and get the same results.

## 3. Outer packet

Every datagram starts with an 8-byte header:

| Offset | Size | Field |
|---|---|---|
| 0 | 4 | magic `"MPLS"` |
| 4 | 1 | version, 1 |
| 5 | 1 | type (below) |
| 6 | 1 | game id (section 8) |
| 7 | 1 | flags, 0 in version 1 |

| Type | Name | Size (bytes) | Body after the header |
|---|---|---|---|
| 0x01 | HELLO | exactly 96 | ce_pub[32] (the initiator's ephemeral X25519 key), echo[8], then zeros to 96 |
| 0x02 | CHALLENGE | exactly 68 | ss_pub[32] (the responder's static key), epoch u32, cookie[16], echo[8] |
| 0x03 | INIT | 112 + sealed first message (≤ 64 + 16) | initiator_index u32, ce_pub[32], epoch u32, cookie[16], AEAD_k1(cs_pub)[48], AEAD_ki(first message) |
| 0x04 | ACCEPT | 48 + sealed answer | receiver_index u32, responder_index u32, se_pub[32], AEAD_r2i(counter 0, KEEPALIVE) |
| 0x05 | PUNCH | exactly 40 | token[16], 16 zero bytes |
| 0x06 | VERSION | exactly 10 | oldest u8, newest u8 (the versions the sender speaks) |
| 0x10 | SEALED | 36 to 1200 | receiver_index u32, counter u64, ciphertext + 16-byte tag |

A responder answers a HELLO whose version it doesn't speak with a VERSION. Any other packet with a version other than
1 is dropped. Unknown types are dropped without an answer.

**No unauthenticated answer is bigger than its request.** A 96-byte HELLO gets a 68-byte CHALLENGE or a 10-byte
VERSION. Anything bigger (an ACCEPT, a list page, a status) is sent only after a valid INIT, which needs a cookie
that proves the sender receives at its address.

## 4. Handshake

This is a three-message handshake in the style of Noise IK. It uses X25519, BLAKE2b (`crypto_generichash`) as the
hash `H`, and ChaCha20-Poly1305 IETF. Each side has a static X25519 key pair (`cs` initiator, `ss` responder) and a
fresh ephemeral pair per handshake (`ce` initiator, `se` responder).

1. **HELLO** (initiator → responder): ce_pub and an 8-byte random echo, padded to 96 bytes.
2. **CHALLENGE** (responder → initiator):
   - The body is ss_pub, the epoch, the cookie and the echo.
   - `cookie = BLAKE2b-128(key = cookie_secret, epoch ‖ address ‖ ce_pub)`.
   - The epoch is `now / 30000`. The responder keeps no state for a HELLO.
   - The initiator checks that the echo matches what it sent. It also checks ss_pub against the pinned key for that
     server, or offers it to `on_server_key` for trust on first use. A key different from the pinned one fails with
     `MPLS_EKEY`.
3. **INIT** (initiator → responder):
   - The initiator sends its index, ce_pub, the epoch and the cookie (both echoed).
   - `k1 = H("MPLS1 k1" ‖ DH(ce, ss) ‖ ce_pub ‖ ss_pub)`; cs_pub is sealed under k1.
   - `ck = H("MPLS1 ck" ‖ k1 ‖ DH(cs, ss) ‖ cs_pub)`; `ki = H("MPLS1 ki" ‖ ck)`.
   - The first inner message (at most 64 bytes) is sealed under ki.
   - The responder accepts the cookie for the current epoch or the one before (30-60 s), recomputed from the
     packet's source address. Only then does it do any Diffie-Hellman work or take a session slot.
4. **ACCEPT** (responder → initiator):
   - The responder sends both indexes and se_pub.
   - `fin = H64("MPLS1 fin" ‖ ck ‖ DH(ce, se) ‖ DH(cs, se) ‖ se_pub)`.
   - `i2r = fin[0..32]` (initiator to responder) and `r2i = fin[32..64]`.
   - A KEEPALIVE sealed with r2i at counter 0 proves the responder holds ss.

All AEAD nonces are 4 zero bytes followed by a big-endian u64 counter. k1 and ki are each used once, at counter 0.
The cookie secret is 32 random bytes and is replaced every 30 s, so a cookie is valid for at most 60 s.

## 5. Sealed packets and sessions

```
header[8] | receiver_index u32 | counter u64 | ChaCha20-Poly1305-IETF(key, nonce = 0^4 ‖ counter, ad = first 20 bytes)
```

- The inner plaintext is one message (section 6), at most 1164 bytes.
- Each direction has its own key and its own counter starting at 0. A counter is never reused; at 2^64 − 1 the
  session must be remade.
- The replay window covers 1024 packets. A counter that is too old or already seen is dropped before decryption. The
  window moves only after the tag checks out.
- A session belongs to one address and port. A sealed packet from any other source is dropped: sessions do not roam,
  so a stolen index is useless off-path.
- A session that is idle for 90 s on the server, or 15 s for a host's answer session, is forgotten. A client keeps
  its session alive with KEEPALIVE every 15 s. If the server is silent for 45 s, the client reconnects with a backoff
  of 2-60 s.

## 6. Inner messages (inside SEALED, or as INIT's first message)

The first byte of an inner message is its type. Lengths are in bytes; "text" is section 2's u8 length + UTF-8.

| Type | Name | From → to | Body |
|---|---|---|---|
| 0x20 | HEARTBEAT | host → master | info with build (below) |
| 0x21 | HEARTBEAT_ACK | master → host | interval_ms u32, expiry_ms u32 |
| 0x22 | UNLIST | host → master | (none) |
| 0x30 | GETSERVERS | browser → master | request_id u32, game u8 (1..9), protocol u32 (0 = any), filter u8, has_cursor u8 (0/1), [cursor 32] |
| 0x31 | SERVERS | master → browser | request_id u32, total u32, more u8, cursor 32, count u8 (≤ 24), count × item |
| 0x38 | GETSTATUS | browser → host | request_id u32 |
| 0x39 | STATUS | host → browser | request_id u32, info with build, player_count u8 (≤ 32), player_count × player |
| 0x40 | PUNCH_REQUEST | browser → master | host_pk 32 |
| 0x41 | INTRODUCE | master → both | peer address, peer_pk 32, token 16 |
| 0x48 | RELAY_OPEN | client → relay | peer_pk 32 |
| 0x49 | RELAY_OPENED | relay → both | channel u32, peer_pk 32 |
| 0x4A | RELAY_DATA | client ↔ relay | channel u32, size u16 (1..1100), size bytes |
| 0x4B | RELAY_CLOSE | either | channel u32 |
| 0x50 | KEEPALIVE | either | (none) |
| 0x51 | BYE | either | (none) |
| 0x7F | ERROR | either | code u16, about u8 (the type it answers) |

The structures inside those messages:

- **info**: game_port u16 (≠ 0), protocol u32, players u8, max_players u8 (players ≤ max_players), flags u8 (1
  password, 2 modded, 4 hardcore, 8 dedicated, 16 relay OK: the host takes players through the relay, 32 console
  peers: the match has Xbox 360 peers behind a bridge; other bits are kept as sent and ignored), name text, map text, mode text, and in HEARTBEAT and STATUS also
  build text (≤ 32).
- **item** (in SERVERS): address, pk 32, info without build.
- **player**: name text (≤ 32), score i16, ping_ms u16.
- **filter bits**: 1 hide full, 2 hide empty, 4 hide password. The master applies them; the client applies them
  again.

ERROR codes are: 1 RATE (slow down; the client backs off 1 s), 2 FULL, 3 NOT_FOUND, 4 BAD_REQUEST, 5 NOT_HOSTING,
6 FORBIDDEN, 7 TOO_SOON.

## 7. Flows

**Hosting.**
1. The host makes a session to the master and sends HEARTBEAT. The listing is keyed by the host's static key; its
   address is the session's source address.
2. The master answers HEARTBEAT_ACK with interval 15 s and expiry 45 s.
3. The host repeats the HEARTBEAT every interval (it clamps what the master asks to 5-300 s, so a master can't make it spin or vanish). Heartbeats closer than 4 s apart get TOO_SOON.
4. A listing not refreshed within the expiry is removed. UNLIST or BYE removes it at once.
5. One key has at most one listing per game: the first heartbeat of a newer session of that key, for that game,
   replaces the older listing (a restarted game, a new address). One key lists at most 4 games; more gets
   ERROR FULL.
6. **Bans (operator only).** The master's operator keeps a list of banned host keys (`mpls-server --ban-file`).
   - The master checks it right after an INIT authenticates, and a banned key gets no answer at all: no ACCEPT and
     no ERROR. So a forged packet can neither probe the list nor make the master look a key up.
   - Banning a key that has open sessions ends them at once, together with their listings and relay channels.
   - Nothing in the protocol can ban or unban.

**Browsing.**
1. `mpls_node_browser_refresh(game, protocol, filter)` makes a session to the master and sends GETSERVERS.
2. Pages come back ordered by host key. `cursor` is the whole 32-byte key of the last host on the page; `more`
   says another page follows. Page requests are paced 125 ms apart.
3. The client keeps at most 2048 rows and at most 16 rows per address from the list. When the master's own address
   is a global one, list rows with non-global addresses (loopback, private, link-local, multicast) are refused.
4. For each row the client makes its own session to the host (HELLO … INIT carrying GETSTATUS). It keeps 32 in flight
   and retries every 700 ms, 4 tries. On the second try it sends PUNCH_REQUEST to the master as well.
5. The ping is measured by the client from GETSTATUS to STATUS. The STATUS replaces the list's info for that row.
6. A row whose status never comes stays with the list's info and ping −1.

**NAT punching.**
1. The master sends INTRODUCE to both sides, with the same random token. It does this only for a host it lists and
   a browser with a live session.
2. Each side sends 4 PUNCH packets 250 ms apart to the other's address and waits up to 5 s.
3. A PUNCH counts only with a token that is expected, unexpired and unused, compared in constant time.

**Relay.**
1. Both clients send RELAY_OPEN naming the other's key. When both have asked, the relay answers each with
   RELAY_OPENED and the channel number.
2. RELAY_DATA is forwarded only between those two sessions.
3. Limits: 4 channels per session, 4096 in total, 64 KiB/s per channel. A channel idle for 30 s is closed.

## 8. Game ids

| Id | Text id (menus) | Game |
|---|---|---|
| 0 | any | (header only: "no game"; refused in GETSERVERS) |
| 1 | cod3mp | Call of Duty 3 |
| 2 | bro | Big Red One |
| 3 | fh | Finest Hour |
| 4 | waw | World at War |
| 5 | cod2 | Call of Duty 2 |
| 6 | cod4 | Call of Duty 4 |
| 7 | bo1 | Black Ops |
| 8 | uo | United Offensive |
| 9 | codclassic | codclassic |

A new game takes the next number. A host lists under the game in its session header. `protocol` is each game's
**compatibility class**: every build that can play with another uses the same number, and a build that can't uses a new
one. The master filters on it exactly (0 = any). A browser shows a different one and does not join it.

## 9. Server limits (defaults; `mpls_limits`)

| Limit | Value |
|---|---|
| sessions | 16384 in total, 64 per address |
| listings per key | 4 (one per game) |
| bans | 65536 keys (a fixed table) |
| listings | 16384 in total, 16 per address |
| relay channels | 4096 in total, 4 per session, 64 KiB/s each |
| packets per source | 30/s with a burst of 60, per IPv4 /32 or IPv6 /64 |
| GETSERVERS | costs 3 packet tokens |
| handshakes | 2000/s in total (DH work) |
| timers | heartbeat 15 s (minimum 4 s), listing expiry 45 s, session idle 90 s, relay idle 30 s |

## 10. Versioning

The version byte is in every header. A new version gets a new number, and the HELLO/VERSION exchange tells a client
that the server is newer or older (`MPLS_EVERSION`). Fields are never reinterpreted within a version. The key
schedule's labels carry the version ("MPLS1 …"), so keys never cross versions.

## 11. Sharing a socket with other formats

A game's list socket can also carry the shared layer's group frames, which start with "XNG". The first byte decides
before anything parses: "MPLS" starts with 'M' and "XNG" with 'X'. A receiver reads up to 1400 bytes, drops bigger
datagrams whole, and hands "MPLS" datagrams to the node, which refuses over 1200 itself. Relayed datagrams are at
most 1100 bytes (RELAY_DATA); a bigger one is refused, never split.

## 12. The server setting

A game names its list server as `host[:port][#key]`. The parts are:
- `host`: a name, IPv4 or `[IPv6]`;
- `port`: 27950 if left out;
- `key`: the server's public key in 64 hex digits, printed by `mpls-server --print-key`.

With a key, only that key is accepted. Without one, the first key seen is offered to `on_server_key` (trust on first
use), and the game stores it next to the setting.
