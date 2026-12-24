# Movement profiles: every player's own movement, without desync

The owner, 2026-11-07: "Ok please make a robust system where every player could potentially have different movements without desync. This will be applied to all games." Then: "no rust engine. it's C++".

This page is the design. The code is `COD_3_WAW_Setup-tool/recomp/src/movesync/`, plain C++ with no game address: `movesync.h`, `movesync.cpp` (profiles, policy, agreement, checks, kernel), `overhead.h`, `overhead.cpp` (the icons over players' heads, section 13), `msnet.h`, `msnet.cpp` (the netcode, section 14). Each game hooks it up as section 8 says.

Status (2026-11-29): protocol 2. The core, the overhead icons and the netcode are built and tested (sections 9, 12, 14). No game uses them yet.

## 1. What can go wrong, by kind of game

Two kinds of game share the project, and they fail in different ways.

| | Who moves a player | What a different movement can break |
|---|---|---|
| **The owner moves** (CoD3 multiplayer on the console and in the recomp: every console runs its own server and moves only its own players, [MP_PROTOCOL.md](MP_PROTOCOL.md) 1, 2) | The player's own machine. Other machines draw the player from position updates (0x23, 125 to 1000 ms apart) and never re-simulate them. | Nothing rubber-bands. The risks are **agreement** (every machine must know who moves how), **fairness** (a machine could claim one movement and use another), and changes made while a player is moving. |
| **The authority moves** (the PC games' client-server model: Call of Duty 2, United Offensive, Big Red One ports; dedicated servers) | The server moves everyone. A client predicts its own player from its unacknowledged commands. | The client must run **exactly** the profile the server runs, command by command. Otherwise every step misses and the client rubber-bands. An original PC copy can only predict the stock movement. |

One system covers both. Its rules hold in either kind of game.

## 2. The rules

1. **One profile per player at a time, named by its bytes.** A profile is every number and switch of one movement (section 3). Its id is the FNV-1a hash of its exact 56 bytes, so two machines with the same id run the same numbers.
2. **Nobody negotiates; everyone computes.** The host's policy (section 5) and each player's facts (request, team, what their machine can run) go into `Resolve`, a pure function. Every machine gets the same answer from the same inputs.
3. **Changes happen only at a spawn or a round start, and each one is numbered.** The owner or the authority promotes the new profile and gives it the next epoch (8 bits). Everyone keeps the last 8 epochs with their start times (`Timeline`). A late packet or a prediction replay therefore finds the profile that was in force at that command.
4. **A player only gets a profile their own machine runs.** Machines announce `Capabilities` (protocol, styles). An original PC copy, an Xbox 360, an older build, or a build that fails the arithmetic check is stock-only. `Resolve` never gives it anything else.
5. **Same bits on every build.** The kernel uses only f32, in a fixed order, without fused multiply-add. `ArithmeticCheck()` runs six contraction-sensitive steps at startup; a build that fails it announces stock-only. `-ffast-math` and `/fp:fast` builds don't compile (section 9 shows why).
6. **Machines compare, player by player.** Each machine's summary is the policy's SHA-256 and every player's slot, team, epoch and effective profile (section 12 says why not one digest). In an owner-moves game, a difference that lasts past the grace time (3 s) is judged by who differs: with the host, or with two or more peers, this machine moves its players stock until the next round start; one odd peer is isolated and shown as out of sync (`Agreement`).
7. **Everything received is untrusted.** Decoders are strict: exact sizes, known values only, every number finite and in range, canonical bytes (re-encoding gives the same bytes). Text is never logged or used as a format string.
8. **Players check in with the host.** Every machine keeps a checked view of every player (`PeerView`), and the host's verdicts are the ones that count. Each remote player's movement is checked against the profile the policy gives them, never one they claim (`MotionChecker`; section 10 has the details). The host decides what to do about a player whose score passes 5.

## 3. Profiles

| Style | Runs | Numbers |
|---|---|---|
| `stock` | the game's own movement, unchanged | none (the game's) |
| `cod4` | the recomp's CoD4 style (game/movement/rules.h `Parts`) | none |
| `quakeworld`, `quake3`, `source` | the kernel (section 4) inside the game's own collision code | all twelve |

**Presets.** For the kernel styles, these are the published default values:

| | QuakeWorld | Quake III | Source (Counter-Strike) |
|---|---|---|---|
| max speed | 320 | 320 | 320 |
| accel / air accel / air wish cap | 10 / 10 / 30 | 10 / 1 / none | 5.5 / 12 / 30 |
| friction / stop speed / edge friction | 4 / 100 / 2 | 6 / 100 / 1 | 5.2 / 80 / 1 |
| gravity / jump | 800 / +270 (adds) | 800 / 270 | 800 / 301.993377 |
| step / crouch scale / max velocity | 18 / game's / 2000 | 18 / 0.25 / 4000 (Quake III has none; every profile here must have one) | 18 / 0.34 / 3500 |
| steps, switches | per command, no fall damage | 8 ms steps, velocity snapped | per command |

**Text form** (settings, logs): `name[,key=value]*`, at most 200 characters, no spaces.

- **Names:** `stock`, `stock+sprint`, `cod4`, `cod4:abcd`, `quakeworld` or `qw`, `quake3` or `q3`, `source` or `cs`. The codes `3` and `4abcd` that rules.h already sends are read as `stock` and `cod4:abcd`.
- **Keys** (kernel styles only):
  - `maxspeed accel airaccel aircap friction stopspeed edgefriction gravity jumpspeed stepsize crouchscale maxvelocity`: plain decimals, at most 12 characters;
  - `stepms` and `jumpcooldown` (`game` for the game's own);
  - `autobhop snap nofalldamage jumpadds`: 0 or 1.
- **Example:** `q3,gravity=400,autobhop=1`.

**Bytes** (format 1, little-endian, 56 bytes):

| Offset | Field |
|---|---|
| 0 | format (1) |
| 1 | style |
| 2 | flags, u16 |
| 4 | twelve f32: max speed, accel, air accel, air wish cap, friction, stop speed, edge friction, gravity, jump speed, step size, crouch scale, max velocity (-0.0 is written as 0.0) |
| 52 | step ms, u16 |
| 54 | jump cooldown ms, u16 (0xFFFF = the game's) |

Text armor: base64url (RFC 4648 section 5, no padding), 75 characters.

**Ranges.** These are what `Validate` refuses outside of:

| Field | Range |
|---|---|
| max speed | 50-600 |
| accel | 0-100 |
| air accel | 0-1000 |
| air wish cap | 0 or 1-1000 |
| friction | 0-20 |
| stop speed | 0-500 |
| edge friction | 1-4 |
| gravity | 100-4000 |
| jump speed | 0-600 |
| step size | 0 or 1-32 |
| crouch scale | 0 or above 0 up to 1 |
| max velocity | 100-4000 (required) |
| step ms | 0-50 |
| jump cooldown | 0-2000 or the game's |

Stock and cod4 must have every number 0 and only their own flags.

## 4. The kernel (one movement step's velocity)

Written from the published formulas (Quake, QuakeWorld, Quake III; no code copied). `dt = msec / 1000`.

```
wish = min(wish_speed, max_speed); crouched: wish *= crouch_scale
on ground and jump and (not held or autobhop):  v.z = jump (QuakeWorld: v.z += jump); leave the ground
on ground:  speed = |v.xy|; under 1: v.xy = 0
            else drop = (max(speed, stop_speed) * friction) * dt (x edge friction near a drop)
                 v *= max(speed - drop, 0) / speed
            add = wish - v.wishdir; add > 0: v += min((accel * dt) * wish, add) * wishdir
in the air: add = min(wish, air_wish_cap) - v.wishdir
            add > 0: v += min((air_accel * dt) * wish, add) * wishdir   (the full wish: air strafing)
max velocity: |v.xy| capped
gravity for the move: GravityEnd(v.z) = v.z - gravity * dt; snap: SnapToUnit (halves to even)
```

The game's own step slide move does the collision, as every hook in game/movement already does.

**Jumps (protocol 2):** never on a 0 ms step (a flood of empty commands can't stack QuakeWorld's added jumps), never while rising faster than 180 units/s (Quake's own "not on the ground" rule), and the profile's jump cooldown counts down in `KernelState`, the same on every machine. Only the horizontal part of the wish direction counts.

## 5. The host's policy

| Mode | Each player gets |
|---|---|
| everyone stock | the game as shipped (the default) |
| everyone same | the policy's `fallback` |
| players choose | their request when it is in `allowed`, else `fallback` |
| per team | `team[t]`, else `fallback` |
| assigned | what the host names for that player, else `fallback` |

Then the capability rule: if the player's machine can't run the result, they get `fallback`; if it can't run that either, stock.

**Timing:** at spawn (default) or at round start only.

**Bytes:**

| Offset | Field |
|---|---|
| 0 | format (1) |
| 1 | mode |
| 2 | timing |
| 3 | table count |
| 4 | allowed count |
| 5 | three zero bytes |
| 8 | fallback, u64 |
| 16 | team[4], u64 each |
| 48 | allowed ids, u64 each, sorted |
| after those | the table: up to 8 whole profiles of 56 bytes, sorted by id |

The policy carries every profile it names **by value**. No machine depends on its own presets matching another build's: the stock profile is the only one known without the table.

## 6. Records, digest, agreement

**Player record** (23 bytes):

| Offset | Field |
|---|---|
| 0 | slot (under 64) |
| 1 | team (under 4) |
| 2 | epoch |
| 3 | requested, u64 |
| 11 | effective, u64 (never 0) |
| 19 | from ms, i32 |

**Digest:** SHA-256 over `MSD2`, the policy's bytes, then per record (in slot order) its slot, team, epoch and effective id. `requested` and `from_ms` are left out: they may differ while in flight. Kept for logs and the vectors; machines compare summaries.

**Summary** (what heartbeats carry): the policy's SHA-256 (32 bytes), a count, then per player in slot order: slot, team, epoch, the effective id's low 32 bits (7 bytes). Of two records for one slot, the greatest by (epoch, effective) counts.

**Agreement** (owner-moves games):

- Peers' summaries are compared every frame, part by part: the policy, and each player's entry (on one side only counts as different).
- Each difference has its own start and ends only when that part is equal again. One shorter than the grace time is the normal moment around an epoch change.
- A player's entry counts against a peer only when that peer or this machine owns the player. Two machines that differ about a third machine's player say that the third's records reach them unevenly (a flood, a bad link), not that either is wrong; the owner compares with both, so a machine that gets a player wrong is still odd to that player's owner. (The simulator's flood run found the cascade: one flooder made every honest machine look odd to the others.) The policy always counts.
- A longer one: with the host, or with two or more peers, this machine moves its players stock until the next round start, logged once; with one peer, that peer is odd.
- A newcomer, and every peer's first report, get three grace times to catch up. A peer silent for 10 s is forgotten.

## 7. How a match runs

**Owner moves (cod3mp):**

1. The host sends the policy.
2. Each machine sends its capabilities, and its players' requests and teams.
3. Every machine resolves every player.
4. The owner of a player promotes the result at that player's next spawn (or round start), and sends the record (slot, epoch, effective, from).
5. Every machine applies the record to its timeline at the spawn it sees, and puts that profile's limits into the player's motion checker (the looser of old and new for 3 s, while updates in flight catch up). It acks the record once it checks the player against it.
6. Summaries are compared.
7. The owner's movement hooks move its own players with their current profile (`msnet::Node::OwnProfile`): one that allows more than the last only once every machine acked its record, or after 2 s.

**Authority moves (PC ports, dedicated servers):**

1. The server resolves and promotes, the same way.
2. It moves each client with that client's profile; the Pmove wrapper puts the rules of the client being moved in a thread-local, as game/movement already does.
3. It puts the epoch in a spare networked player-state field. Which field is the adapter's choice per game.
4. It sends the records reliably (a config string).
5. A client predicts each command with `Timeline::ByEpoch(epoch in the snapshot)`. If it doesn't have that epoch yet, it doesn't predict until the record arrives.
6. Original clients are stock-only, so the server moves them stock.

**Late joiners** get the policy and every record in full (`Timeline::Reset`). **A gap in epochs** (`Apply` reports it) asks the owner or authority for a full record.

## 8. Hooking it up (each needs its owner's claim)

| Game, part | What to add | Whose area |
|---|---|---|
| Both programs' builds | `movesync.cpp` in the cod3 and cod3mp targets. No special flag is needed: the file turns off contraction itself and refuses fast math. Call `ArithmeticCheck()` once at startup and log the result. | recomp CMakeLists (shared) |
| cod3 (campaign) | The one player's profile from the settings (`ParseProfile`); `rules.h`'s `MoveRules` made from a stock or cod4 profile; the kernel styles' hooks (QUAKE_MOVEMENT.md 4) | movement chat, claude-setup, claude-5d |
| cod3mp, same machine (split screen) | Each local player's profile (`cod3mp_movement`, `_2` to `_4`, now also any text form). The Pmove wrapper (mp-movement-design 1, 5) sets the profile of the client being moved. | claude-9b (stages 1, 2) |
| cod3mp, between consoles | msnet's packets over the transport: the port-only peer notice (0x70, broadcast, printable, at most 96 bytes, so base64url of at most 64 bytes: msnet's `mtu`). `Node::OnPosition` on the position update handler (0x823F9528), `OnRemoteSpawn` on the spawn. The session layer's calls (`StartMatch` with the map's number, `PeerJoined`, `SlotJoined`, `HostChanged`). Faster position updates for fast profiles: stage 4's `cod3mp_net_update_hz`, per player. | claude-9b, mp-network |
| cod3mp, the icons | `overhead::Board` once a frame per remote player from `Node::SignalsFor`; drawn at IGOHeadIcons with the alpha and scale `Show` gives, behind the game's own line-of-sight test for enemy names; the corner icon from `Board::Local`. A setting for the viewer's mode, one for the host's suspicion view (off). | acct2-ocr (hud_overlay), claude-9b |
| PC ports (CoD2, United Offensive, Big Red One) and dedicated servers | The server's per-client Pmove wrapper, the epoch field, the records in a config string, prediction by epoch | cod2-uo-decomp, acct2-bro, mp-network |

## 9. Tests

`dev/agents/acct2-decomp/tests/test_movesync.cpp` (private, like game/movement's `test_rules.cpp`) has two parts:

- **Unit checks (645).** Including every attack in section 10, every edge case in section 12, and: hash test values, base64url strictness, presets and their text forms, refused text and bytes, policies and `Resolve`, timelines with wraps, gaps and stale records, the digest and summaries, agreement timing, motion checks, kernel cases, and `ArithmeticCheck`.
- **Vectors** (`tests/vectors2.txt`, protocol 2, 2,762 lines; `vectors.txt` was protocol 1). Profiles, resolutions, digests and summaries, 2,400 kernel steps over six profiles (one with a jump cooldown, some 0 ms steps), 300 snap and gravity values, and 22 motion sequences (120 Hz, teleports, NaN), with every float as its bits. One build writes them; every other build must reproduce them exactly.

`test_msnet.cpp` (section 14) runs the icons' rules and whole simulated matches.

**Results, 2026-11-07** (the counts are for the vectors):

| Build | Result |
|---|---|
| GCC 13 in the cloud chat, at -O0, -O2, and -O3 with x86-64-v3 | all equal |
| GCC 13 on the owner's PC | all equal |
| Clang 18 | all equal |
| Windows, built with the project's llvm-mingw (Clang 23, x86-64-v3) and run under Wine | all equal |
| Clang with `-ffp-contract=fast` (fused multiply-add) | 133 of 2,000 kernel steps and 2 of 300 gravity values differ; `ArithmeticCheck` fails |
| `-ffast-math` | also let a NaN profile through; now refused at compile time |

That last pair is the reason for rule 5.

**Results, 2026-11-29** (protocol 2; `test_movesync` 647 unit checks and `vectors2.txt`, `test_msnet` 1,337 checks):

| Build | Result |
|---|---|
| GCC 13 and Clang 18 in the cloud chat, at -O2, and with the address and undefined-behaviour checkers | all pass, the vectors equal |
| GCC 13 and Clang 20 on the owner's PC, at -O2 (and GCC with both checkers for `test_movesync`) | all pass, the vectors equal |
| Windows, built with the project's llvm-mingw and run under Wine on the PC | all pass, the vectors equal |
| Clang with `-mfma -ffp-contract=fast` | 164 of 2,400 kernel steps and 4 of 300 gravity values differ; `ArithmeticCheck` fails, as it must |
| The simulator, 128 seeds of every run (cloud, GCC -O2) | all pass |

(The PC's run of the simulator with the checkers didn't finish within 15 minutes while the PC was busy; the cloud's did.)

## 10. Abuse: what this stops, and what needs the host

The owner, 2026-11-07: "Please double check this can't be used for malicious behaviour IE speed hacks or forcefully teleporting." "like they need to check in with the host." "or aimbot or DMA or memory injections. Basically we need this to be a safe environment."

**What movesync itself stops** (each one has a test in `test_movesync.cpp`):

| Attack | What stops it |
|---|---|
| Declare a fast profile so your own checks loosen | `PeerView` checks every claim against `Resolve`. A claimed other profile is reported (`kWrongProfile`) and its limits are never used. |
| Speak for another player, or send a policy without being the host | Only the session's owner of a slot may speak for it (`kNotOwner`), only the host for the policy (`kNotHost`). Owners come from the session layer, never from a movesync message. |
| Speed hack in an owner-moves game | Per update: reported speed, rise, distance and climb (`kSpeed`, `kRise`, `kDistance`, `kClimb`). Over 2 s or more: total distance (`kSustained`) catches a hack 10 % over the ceiling that each update's slack would hide. The test catches a 20 % hack that even reports a legal speed, and passes a fair top-speed sprint with 80 ms of arrival jitter. |
| Teleport | `kDistance` on the update. Nothing the player sends can excuse a jump: only events the checking machine saw itself (a spawn, a vehicle exit, knockback it applied), at most one a second; asking more is reported (`kExcuseFlood`). |
| Switch to a looser profile mid-life | New, looser limits start only at a spawn the checking machine saw; until then the old ones stay. A new epoch without a seen spawn is reported (`kChangeWithoutSpawn`) and gets the stricter of both. Requests change at most once per 5 s (`kTooSoon`; a later one waits, never dropped). Marking every record "full" gains nothing. |
| Withhold records, or claim a profile a late joiner can't check | Updates before the first record, or while it can't be checked, go unjudged for 3 s only, then with the stock or the stricter limits. An unexplained first look is reported if the next spawn brings no new epoch. |
| Go silent, then reappear; send NaN; fly while running; stack jumps with empty commands | Section 12: S2, S3, S4b, S7. |
| Inflate your own measured jitter to loosen the checks (a lag switch) | The link's jitter widens the bounds to 500 ms at most, and shows as the lagging icon to everyone. |
| Flood the others, or replay packets | Each peer's own budget (the flood costs the flooder), a 256-id replay window per peer (section 14). |
| A griefer reports a wrong summary | It is the odd one, shown out of sync; one alone can't stop anyone. Two make everyone fall back to stock until the round start: who is right can't be told. |
| Timescale speed hack against a server (client-server games) | `CommandClock` grants each command at most the real time that passed, plus a 500 ms burst. No saving up: idling 10 s buys 500 ms, not 10 s. The test asks for twice real time and gets real time. |
| Hostile numbers | Strict decoders, finite and in-range numbers. Tighter ranges: speed at most 600, jump at most 600, step at most 32, gravity at least 100, a speed ceiling (at most 4000) on every kernel profile. The kernel clamps its inputs: a NaN, infinite or non-unit input moves nowhere, at most 200 ms per step, every velocity component within 8000. |
| A two-faced host (different rules to different players) | The summary carries the SHA-256 of the whole policy: two different policies can't share it, so the players disagree with the host and move stock. |
| A two-faced client (records say one profile, its summary another) | Its summary disagrees with everyone's view of it: it is the odd one (the simulator's cheats run). |
| A miscompiled build | `ArithmeticCheck`, plus fast math refused at compile time: such a build is stock-only. |

**What no check on a player's own machine can stop.** In CoD3's peer-to-peer model, each console is the authority for its own players, and today also for its own shots:

- the shooter decides hits;
- the victim's console applies the damage number from a 0x28 message as sent (claude-9b, `c9b-think/mp-lag-compensation-design.md` 1).

A modified console can lie within the checks' slack and decide its own hits. **An aimbot, a wallhack that reads memory (including from a DMA card, which reads RAM from outside the operating system), and injected code all run on the cheater's own machine.** Software on that machine can always be bypassed, and the project doesn't touch DRM or ship kernel drivers. The defence has to be that **the cheater's machine decides nothing that matters and receives nothing it shouldn't see**:

1. **Movement checked by the host** (built here: `PeerView`, `MotionChecker`). In host-authority mode, the host moves everyone from their inputs and clients predict (sections 1, 7, and `CommandClock`). Then a modified client can only send inputs. Matches are PC only, so all peers run our builds and such a mode is possible.
2. **Shots checked by the host.** claude-9b's design: the shooter sends the shot to the host. The host re-traces it against its timed history of positions with a bounded rewind, and checks the fire rate, ammo and spread. The victim's console stops obeying raw 0x28 damage. This stops magic bullets, silent aim, impossible shots and forged kills.
3. **Information hiding.** The host sends each player only the players they could see or hear, so a wallhack, even over DMA, has nothing to show.
4. **Aimbots** produce legal inputs, so no system can block them outright. The host can only flag patterns for review: view snaps faster than a hand, reaction times, hit rates through smoke.

Items 2 to 4 are netcode: claude-9b's and mp-network's area, and claims are needed. Until they exist, a match with another console should stay stock and be treated as trusting the other players. That is mp-movement-design's rule already.

## 11. Open

- The cod3mp transport between consoles: msnet (section 14) is the protocol; carrying its packets on the port-only notice, and the session layer's calls, are claude-9b's and mp-network's. Until then, matches with another console stay stock, as mp-movement-design already decides.
- Drawing the overhead icons (section 13) at IGOHeadIcons, with the game's own line-of-sight test: acct2-ocr's hud_overlay.
- Tuning against real links: the thresholds (section 13) and the motion checker's slack are from the simulator, not from matches.
- Per game: the spare player-state field for the epoch (PC ports).
- The kernel styles' hooks in cod3 and cod3mp (QUAKE_MOVEMENT.md).
- `GameLimits` for each game: cod3mp's numbers are in the test.
- Check the Source preset against the CS2 values read from the installed game on the owner's PC: dropped, CS2 is off limits.

## 12. Online play: edge cases, glitches and desync (2026-11-29)

The owner, 2026-11-29: "Continue refining the movement logic. Test for severe edge cases, account for online play and the potential for glitches or desync". Each case below has a check in `test_movesync.cpp` (S, D, G) or a run in `test_msnet.cpp` (section 14).

**Protocol 2.** Every change that alters what machines compute together raises `kProtocol` to 2: the jump rules, the 120 Hz history, and the per-player summary. A protocol 1 machine counts as stock-only, so it is never given a profile it would move differently.

**Severe cases (cheats and broken input):**

| Case | What happened before | Now |
|---|---|---|
| S1: 120 position updates a second | The 2 s check compared against the update 2 s back, which a ring of 8 no longer held at 120 Hz | A history of one sample per 100 ms (64 samples, 6.4 s at any rate), and a check over the longest span too |
| S2: go silent, then reappear far away | A gap was judged per update only | Every gap is judged over its whole length: going quiet buys no teleport |
| S3: NaN, infinite or off-map positions | Every comparison with a NaN is false, so it passed every check | `kInvalid`, never recorded; the next good update is judged against the last good one |
| S4: a slow fly hack | 34 units of slack per update allowed 4,000 units a second at 120 Hz | `kSustainedClimb` over 2 s and more: one jump's apex plus a ladder's speed |
| S4b: fly while sprinting | The 2 s check allowed the climb *plus* the distance covered | The larger of a ladder's climb and 0.6 of the distance (no map climbs steeper on average over 2 s) |
| S5: excuses | A spawn's excuse stayed open; a bounded one did too | An excuse covers the first update within 2 s only; a bounded one restarts the windows after it |
| S6: the clock goes back (a map change) | The negative gap was ignored for good | Back more than 5 s is a new clock: the checker starts again |
| S7: jumps | 0 ms commands stacked QuakeWorld's added jumps; a wish direction with a z part changed speed | No jump on a 0 ms step, none while rising faster than 180 units/s; the profile's jump cooldown counted in the kernel (the same on every machine); only the horizontal part of the wish direction counts |

**Desync and false reports (honest players on bad links):**

| Case | Now |
|---|---|
| D1: two request changes within 5 s | The second waits and is applied, never dropped; the owner spaces its own the same way |
| D2: the team | Each machine reads the game's own team; never from a message |
| D3: a record before the facts or policy it follows | Held, taken when they arrive, reported only after 3 s (and not while facts are still waiting) |
| D4: a looser record before the spawn notice | The old limits stay until the spawn (within 2 s); none: reported, stricter of both |
| D5: a late joiner sees a player on a profile from before a policy change | Taken with the stricter limits (gains nothing), not reported; reported only if the next spawn brings no new epoch |
| D6: one griefer | It is the odd one (`OddPeers`), the match goes on; the host differing, or two peers, move everyone stock |
| D7: the stock fallback | Always taken at once, without a spawn |
| D8: host migration | The promoted guest keeps the old host's rules until the map ends, and passes them on to joiners |
| D9: leave and rejoin | A join always starts the slot afresh |
| D10: the 8-bit epoch wraps | A wrapped epoch far ahead is a gap; the full record answers it; a "full" flag on an ordinary record gains nothing |
| D11: two copies of one slot | The greatest counts in the digest and the summary |
| D12: a busy match | Machines compare each player's entry, not one digest of everything (below) |
| D13: updates before a player's first record | Not judged for 3 s (the record may be in flight), then with the stock limits |
| D14: an epoch change while updates are in flight | For 3 s the looser of old and new is allowed; the owner moves with a profile that allows more only once every machine has acked its record (at most 2 s) |
| G1: a late excuse | An excuse that comes within 300 ms of a flagged update takes that flag back |

**Why a per-player summary (D12).** In a busy match some record is always in flight somewhere, so two machines' whole states are almost never equal at the same moment. A test on one digest of everything either never settles, or has to forgive every change; the 11-07 version forgave every change, so a machine out of step that kept changing was never caught. The summary is the policy's SHA-256 plus each player's slot, team, epoch and the low 32 bits of the effective id (7 bytes a player). Each entry changes only at that player's spawns, so it is equal nearly all the time, and each difference has its own clock: it is a real one when it lasts past the grace time (3 s). The D12 check runs 30 s with a spawn every 200 ms: the whole states were equal under 30 times in 300, and nobody was ever odd. One player moved differently is odd after the grace, however much else changes.

## 13. Overhead icons (2026-11-29)

The owner, 2026-11-29: "there's also icons that'll float above the head when a network or game issue comes up. Please add and flush out their logic along side these."

`overhead.h`, `overhead.cpp`: the logic only, no drawing and no game address. Once a frame the adapter feeds each remote player's signals (msnet's `SignalsFor`, plus alive and the update interval), asks `Show` for each player a view could draw, and draws the icon at the head (the game's IGOHeadIcons place) with the alpha and scale it gets.

**Icons, highest first** (one per player):

| Icon | On | Off |
|---|---|---|
| Connection lost (pulses) | nothing from their machine for 3 s, or a living player's updates stopped for 3 s | both fresh again |
| Lagging (pulses) | an update gap of 4 intervals (at least 400 ms), or jitter of 150 ms | 1.5 s clean, jitter under 80 ms |
| Out of sync | their machine is the odd one (`Agreement::OddPeers`) | agrees again |
| Packet loss | 12 % of their numbered packets lost (of the last 128) | under 8 % |

(128 packets are about 30 s of a settled peer's msnet traffic, with a spread of 3.5 % at 20 % loss, so the loss icon is slow and can lag the truth. An adapter that numbers the game's own position updates can pass their loss instead: 120 a second.)
| High ping | round trip 250 ms | under 200 ms |
| Loading, away, low frame rate | their own report (frame rate under 20 for 2 s) | the report changes or is 5 s old |
| Safe movement | their machine moves its players stock this round | the round start |
| Old version | their build is what keeps them from the policy's profile | 5 s after each spawn |
| Suspicious | the host's view only, when the host turns it on: the motion checker's score passed 5 | under 3 |

**Rules that keep it honest:**

- Network icons come only from what this machine measured itself. A player can't hide their own lag icon, or put one over anyone else.
- What a player says about their own machine is shown as theirs, at most one change every 500 ms, and never above a network icon.
- **Never through walls for an enemy**: an icon shows over an enemy only when the view can see that head (the same trace as the game's enemy names) and within 2,500 units. Otherwise it would be a wallhack. Teammates: in sight, or through walls where the game draws teammates' names through walls. The viewer's own setting: off, teammates only, everyone.
- The checker's suspicion is never shown to players, and never while a network icon explains odd movement.
- Every icon has an on mark, a lower off mark and a shortest time on (1 s); fades in over 150 ms and out over 300 ms; scale 0.5 to 1 by distance. Nothing flickers at 120 updates a second.
- This machine's own connection gets a corner icon, never one over its own head: connection interrupted (nothing from the host for 1.5 s), safe movement.

## 14. msnet: the netcode (2026-11-29)

The owner, 2026-11-29: "it might be a good idea to start netcode work along side this."

`msnet.h`, `msnet.cpp`: what machines send each other so every player's movement stays agreed. Transport-agnostic: `Tick` hands out packets for every other machine of the match, `Receive` takes what came from a peer, and the adapter carries the bytes (cod3mp: a port-only peer notice, as base64url where it must be printable; a PC port: its own netchan or a config string). The session layer (never a message) says who hosts, who owns which slot, and the match number.

**Header** (10 bytes): `M`, `S`, protocol, kind, match, packet id (u16), message key (u16), fragment (index, count).

| Kind | From | Carries |
|---|---|---|
| Policy | the host | version, the policy's bytes |
| Assign | the host | slot, version, id (assigned mode) |
| Facts | a player's owner | slot, version, request, capabilities |
| Record | a player's owner | full flag, the 23-byte record |
| NeedFull | anyone | owner, slot: "send that player's full record" |
| Heartbeat | everyone | failed, own status (frame rate band, away, loading), send time, echoes |
| Ack | everyone | entries of (sender, kind, slot, version) |
| Summary | everyone | version, the agreement summary (section 6) |

**What it does:**

- **State, not streams.** The policy, assignments, facts, records and each machine's summary are versioned items. Each peer acks the version it holds. An item goes again every 250 ms until every peer acked it, and every 5 s anyway, so a lost ack or a late joiner heals by itself. A newcomer gets everything again.
- **A record is acked only once the receiver checks the player against it** (`PeerView::Settled`: not held, not an unexplained first look, not waiting for a spawn). The owner moves with a profile that allows more only after every peer acked, or after 2 s. A gap is never acked; it asks for the full record.
- **Matches.** Every packet carries the session's match number, so nothing from an earlier map is applied in a later one (a delayed record would otherwise stick a machine on the old map's epoch 5).
- **Numbers.** Every packet is numbered by its sender and broadcast, so each receiver measures loss exactly. A 256-id window drops duplicates and replays. A sender far behind (a restarted process) starts a new window. An outage (3 s of nothing) restarts the loss measure: an outage isn't loss.
- **Fragments.** Up to 16. Every resend of one item version carries the same message key, so the receiver builds it from the fragments of all attempts: an 11-fragment policy at 30 % loss arrives within 2 s, where whole-message resends need about nine attempts. One partial message per kind and peer; the newest key wins.
- **The summary is an item, not part of the heartbeat.** A new version when it changes (at most every 200 ms), resent until every peer has it. Every peer must hear of each change within the grace time, and a summary of three fragments sent once is lost one time in two at 20 % loss: the simulator found an honest machine falsely odd after 11 incomplete heartbeats in a row. Any packet from a peer keeps its last summary standing (`Agreement::Seen`).
- **Heartbeats**, twice a second: the machine's own status, send times and echoes for the round trip; the send times also give RFC 3550's interarrival jitter. Twice a second because 3 s of nothing is an outage (six lost in a row: 1 in 15,000 at 20 % loss), and loss needs numbered packets to be measured within seconds.
- **Jitter widens the motion checks**, to at most 500 ms, so a lag switch can't buy a second of slack.
- **Budgets.** Each peer has a token bucket (250 messages a second, a burst of 500; a peer's own traffic stays under about 140). A flood costs the flooder its own messages. Acks go out at most every 50 ms, several to a message: one ack message per 120 Hz tick was more than everything else together, and put honest peers over the budget at 20 % loss (the simulator found it).
- **The owner's side.** Promotes at a spawn (with round-start timing, only at a round start's spawn or a player's first). Applies its own request changes with the 5 s spacing every receiver uses. Answers a gap with a full record. When its agreement with the host fails, it moves its players stock at once, as a new epoch everyone takes.
- **Refusals are counted against the sender**, never the player it named: a message for someone else's player, or a policy from a machine that isn't the host, raises the sender's `refused` count and is never acked. A resend heals a race with the session layer's join.

**The simulator** (`dev/agents/acct2-decomp/tests/test_msnet.cpp`, private). Machines run whole matches at 120 Hz over simulated links that lose, duplicate and reorder msnet's packets. The game's own channel keeps its order and loses position updates; its spawn and death events are reliable. Honest players run at 90 % of their profile's top speed and jump. Scenarios:

| Run | What it shows |
|---|---|
| Clean | Four machines, two players each, four different profiles; two request changes 1 s apart. Everyone agrees, nobody is flagged or reported, no icon over anyone, under 12 packets a second each |
| Lossy | 20 % loss, 5 % duplicates, 40 to 120 ms. The same, and the loss icon up over everyone at least 80 % of the time; never connection lost or out of sync |
| Session | 10 % loss: a policy change, a late joiner, a leave and rejoin as a new process, the host leaving (migration), a joiner after it (gets the rules passed on), a staggered map change |
| Cheats | Speed hack, teleport after silence, fly, and a modified client that claims Source in its records: each flagged by every other machine; the claim reported and its limits never used; that client the odd one; suspicion only in the host's view |
| Griefer | A wrong policy in its summary: the odd one, out-of-sync icon over its players, nobody else stopped. A second griefer: everyone moves stock. (A lie about a third machine's player counts only with that player's owner) |
| Disconnect | A pulled cable: connection lost over its players within 3 s, connection interrupted in its own corner; everyone catches up after it, icons gone |
| Flood | 3,750 junk packets a second from one machine: the others go on, and agree with each other |
| Fuzz | 200,000 junk and mutated packets into one node: nothing breaks, and it still takes a real stream afterwards |
