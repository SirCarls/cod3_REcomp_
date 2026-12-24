# Hold or press

What a tap and what a hold of a button do, in every game, and where a player changes it. Two choices in Call of Duty 3
used to be one word, "hold". They are separate, and each now names its button.

## Call of Duty 3

| Row | Choices | Starts as | Setting |
|---|---|---|---|
| Sprint button | Hold; Tap or hold | Hold | `cod3_sprint_toggle` |
| Use on controller | Press; Hold 50 to 1000 ms | Hold 250 ms, the game's own | `cod3_use_hold_ms` |
| Use on keyboard | Press; Hold 50 to 1000 ms | Press | `cod3_use_hold_kbm_ms` |

They are in the game's Pause > OPTIONS (multiplayer: GAMEPLAY; campaign: MOVEMENT), in F2 under "Hold or press", and in
the setup tool.

**Sprint button.** Holding it always sprints, with either choice. With *Tap or hold*, a tap (shorter than a quarter
second) while running also keeps you sprinting. That ends when you stop, aim, fire, crouch, go prone, run out of breath,
get on a gun or into a vehicle, or tap again. A tap while standing does nothing.

**Use.** How long Use is held before it takes a weapon, a mounted gun or a vehicle seat. On a controller the same button
reloads: let go sooner, or press it with nothing in reach, and it reloads. The keyboard has a reload key of its own, so
its Use key needs no hold. The hints on screen say "Press" or "Press and hold" to match the player who sees them, for the
device they last used. This time is only for Use. Nothing else reads it: not sprint, reload, crouch, aim or grenades.

Not changed by it: a few level scripts time a hold themselves, such as planting a charge. Their hints stay as written.

### Split screen

Each player has their own Sprint button and Use on controller. A player opens the pause menu on their own controller and
changes them there; F2 has them by player. Players 2 to 4 start as "Player 1's", which follows player 1 until they pick
something. Their settings end in `_p2`, `_p3` and `_p4`. For Sprint: -1 player 1's, 0 Hold, 1 Tap or hold. For Use: -1
player 1's, -2 the game's own, or milliseconds. The keyboard and mouse belong to one player (`cod3_kbm_player`), so Use
on keyboard is one setting and goes with them.

### Other hold or press choices in Call of Duty 3

| What | Where |
|---|---|
| Aim: hold or toggle | Controllers: the game's own TOGGLE ADS row, one for each player. Keyboard and mouse: F2 > Controls, "Aim toggle" (`cod3_aim_toggle_kbm_p1`) |
| Crouch and prone: hold or toggle | Which action the key is bound to (F2 > Controls, [KEYBINDS.md](KEYBINDS.md)) |
| Hold to skip a cutscene | Campaign, Pause > Options > GAMEPLAY, HOLD TO SKIP (`cod3_skip_hold_ms`) |

## The other games

| Game | Hold or press choices |
|---|---|
| Big Red One | "Use button" (`g_useholdtime`): how long Use is held, in milliseconds. The game's own is 10, which is a press. Aim: hold or toggle (`game.aim_toggle`). Sprint is held |
| Call of Duty 2 | Aim, crouch and prone can each be bound as hold or toggle. Sprint (a port option) is held |
| Finest Hour | None: Use is a press in this game |
| World at War, Call of Duty 4, Black Ops, Call of Duty Classic | The port adds none. The games' own controller layouts decide |

## How it works

- `game/movement/sprint_latch.{h,cpp}`: what a tap does, one object for each player. No game addresses, tested on its own
  (`game/movement/tests/test_sprint_latch.cpp`).
- `game/movement/sprint_choice.{h,cpp}`: each player's choice.
- `game/movement/tap_sprint.{h,cpp}`: one player's tap carried out on the game's own button. `sprint_sp` (with
  `sprint_input`) joins it to the campaign's commands, `sprint_mp` to multiplayer's.
- `game/use_hold.{h,cpp}`: each player's Use time and which device they last pressed Use on. The game reads its hold time
  in one place (campaign 0x8254A4F4, multiplayer 0x8256B578), and the hook there answers for the player whose Use it is.
- `game/use_hold_clock.{h,cpp}`: how long each player's Use button was really down. No game addresses, tested on its own
  (`game/tests/test_use_hold_clock.cpp`). `game/use_hold_check.{h,cpp}` gives the game its answer from it.
- `game/menu_hold_rows.{h,cpp}` and `ui/f2_hold_or_press.{h,cpp}`: the rows in the game's menu and in F2.
- `game/movement/finished_commands_mp.cpp`: the one place multiplayer looks at a finished command. Sprint and aim assist use it.

Every time here is real time, also in slow motion, where the game's own clock runs slower. A key counts from when it went
down to when it went up, not by the frames the game saw it in: the port tells the game when each key really moved
(`game/keybinds/binds.cpp`), and the hold ends with the finger even when the game hears of the release a frame later. So a
tap stays a tap at 5 frames a second. A controller is read once a frame, so its times are known to within a frame. The
game looks at Use once a frame: a hold never ends early, and ends at most one frame late. A press is seen in the next
frame and acted on in the one after, as every button of the game.

To see it work: `cod3_debug_sprint` logs each change of a player's sprint, and `cod3_debug_use_hold` logs each Use with
the player, the device and how long it was held.

## What was wrong (2026-12-22)

- **Hold to sprint stopped working.** The old *Toggle* threw a held button away: a press while standing did nothing, and
  after aiming or firing, a button still held did nothing until it was pressed again. The Use time and the Sprint button
  both said only "hold", so the two were easy to mix up: a play log shows the Sprint button switched to Toggle eight
  seconds before the Use time was set. The Use time never touched sprint. A held button now always sprints, and every row
  names its button.
- **Multiplayer had no Sprint button choice**, for one player or in split screen. It has one for each player now.
- **The keyboard's Use key waited like the controller's button**, which waits only because it also reloads.
- **Aim assist marked the wrong player.** With the mouse given to player 2, 3 or 4, "no aim assist for mouse aim" was put
  on player 1. It now goes with the mouse.
- **In multiplayer the Use key (F) could not get out of a jeep.** The keys never press a controller button that the vehicle
  uses for driving, and in multiplayer X is both Use and the jeep's handbrake. Getting out has no driving key of its own, so
  the Use key now presses X there, as a controller does. SPACE stays the handbrake alone.
- **Multiplayer's vehicle and tank hints always said "Press and hold"**, whatever was picked. The game hands those two over in
  another form than its other hints, and only the others were read. Both forms are read now.
- **Below 10 frames a second, times were wrong.** A Use hold of 400 ms took 800 ms at 5 frames a second, because it ran on
  the game's clock, and a short tap of a key stayed down for two frames, long enough to count as a hold.
