# Camos and gloves from your other Call of Duty games

The setup tool can take gun camos and first-person arms (with their gloves and sleeves) out of other Call of Duty
games and make them usable in Call of Duty 3. Everything is made on your PC from files you own: the project ships no
camos and no gloves, and your own files are only read, never changed.

Only you see what you add. Nothing is sent to other players, and nothing in the game's rules changes.

| Read on for | |
|---|---|
| [How to use it](#how-to-use-it) | the three steps |
| [Which game gives what](#which-game-gives-what) | what is read directly, and what you export first |
| [Camos](#camos) | which pictures, how to make one move, full size |
| [Arms and gloves](#arms-and-gloves) | which models, and their pictures |
| [In the game](#in-the-game) | the F2 menu's rows and their settings |
| [When something is missing](#when-something-is-missing) | what the messages mean |
| [Without a window](#without-a-window) | the same from a terminal |
| [formats/camos_and_arms.md](formats/camos_and_arms.md) | for people who change the code: the files, the readers, what was found and why |

## How to use it

1. Build Call of Duty 3 (the setup tool's **Set up** page). A game built before this page existed has to be built once
   more, or it doesn't know the new files.
2. Open the page **Camos & gloves** and press the button that fits what you have:

   | You have | Button |
   |---|---|
   | a folder with nothing but camos in it | **Add a camo pack...** Every picture in it becomes a camo. |
   | a whole game, a mod, or a folder of exported files | **Add from a game or mod...** Only the camos in it are taken. |
   | single pictures, or a .zip of them | **Add pictures...** |
   | a game with arms, or a folder you exported models into | **Add from a game or folder...** (under Arms and gloves) |
   | exported models, whatever they are called | **Add model files...** |

   The bar at the bottom shows how far it is. **Cancel** stops it, and what was made until then is kept.
3. In the game, press F2 and open **GAME > Camos**. Choose a camo and a pair of arms for all guns, or for one gun. If
   the game was running while you added something, press **Look again** there first.

To take something out of the game again, choose it in the page's list and press **Remove**. Your own files stay.

Adding the same files again replaces what they made before; nothing is there twice. Pick the same folder each time:
the picked folder's name is part of what tells two packs apart.

## Which game gives what

| Game | Camos | Arms and gloves |
|---|---|---|
| Call of Duty, United Offensive, Call of Duty 2 | it has none | read from the game |
| World at War | it has none | read from the game |
| Call of Duty 4, Modern Warfare 2, Black Ops, Modern Warfare 3 | read from the game | read from the game |
| Black Ops II, III, 4 and Cold War | export first | export first |
| Ghosts, Advanced Warfare, Infinite Warfare, WWII | export first | export first |
| Modern Warfare Remastered, Modern Warfare 2 Campaign Remastered | export first | export first |
| Any other Call of Duty | export first | export first |
| A Black Ops III mod (its Steam Workshop folder) | read from the mod | export first |

**Read from the game** means: pick the game's folder and you are done.

**Export first** means: the game keeps these files packed or locked in a way this tool doesn't open, and it has no keys
to do so. An exporter reads them out of the game for you. [Greyhound](https://github.com/Scobalula/Greyhound) is one; its
page says which games it reads and what the newest ones need besides. Save the camo pictures, or the first-person arms
with their pictures, and then pick the folder they were saved in.

You can also pick a folder that holds several games: the tool tells you for each one what to expect.

## Camos

Any picture can be a camo, your own too: **Add pictures...** takes it.

### Pictures

The tool reads `.iwi`, `.dds`, `.tga`, `.gif`, `.png` and `.bmp`, on their own or inside `.iwd`, `.pk3`, `.zip` and
Black Ops III's `.xpak`. It doesn't read `.jpg`, `.tif` or `.webp`: save those as `.png` first.

The end of a picture's name says what it is for. Pictures in one folder whose names differ only there are one camo:

| The name ends in | It is |
|---|---|
| nothing special, or `_c`, `_col`, `_color`, `_colour`, `_d`, `_diff`, `_diffuse`, `_albedo` | the camo's colours |
| `_s`, `_spc`, `_spec`, `_specular` | where it shines |
| `_env` | what it mirrors |
| `_n`, `_g`, `_o`, `_ao`, `_e`, `_m` and their long forms | not used on guns (bumps, gloss, shadow, glow, masks) |

From a whole game the tool takes the pictures that are named as gun camos (`camo_tiger`, `weapon_camo_gold`) and leaves
uniforms, vehicles and menus with "camo" somewhere in their names. In any other folder it takes every picture with
"camo", "packapunch" or "pap" in its name.

### Moving camos

| You have | What to do |
|---|---|
| an animated `.gif` | Nothing. It moves as the .gif does. |
| a sheet with all frames in one picture | Say the grid in its name: `fire_4x3_c.png` has 4 frames across and 3 down. |
| a pattern that should slide over the gun | End its name in `_scroll`. |

To choose the speed or the name yourself, put a text file beside the picture, called `<picture>.camo.txt`, or `camo.txt`
for all camos in the folder. Every line is optional:

```
# Lines like this one are notes for yourself.
name = Dragon Fire
crawl = 0 0.12
frames = 4 x 3
frame_count = 11
frames_per_second = 12
scale = 2
```

| Setting | What it says |
|---|---|
| `name` | The name in the lists. |
| `crawl` | How far the pattern slides in a second, in pattern widths: to the right, then downwards. |
| `frames` | A sheet's frames: across x down. |
| `frame_count` | How many frames the sheet has, when its last row isn't full. |
| `frames_per_second` | How fast the frames change. |
| `scale` | How often the pattern repeats across the gun. |

Without it a sliding camo moves 0.12 pattern widths a second and a sheet shows 15 frames a second. All of it follows
real time, so a camo moves the same at 5 frames a second and at 500.

### Full size

A camo is used at its full size, up to 8192 x 8192 pixels. It is loaded when a gun that wears it comes on screen, and
given back when none does, so only what you see takes video memory. If your graphics card has little of it, lower
**Largest size** in F2.

## Arms and gloves

A pair of arms is a game's whole first-person model: hands, gloves, sleeves and watches. It takes the place of the
soldier's own arms and moves with Call of Duty 3's own animations, its fingers where the game's fingers are.

- **From a game** the tool tries every first-person model with "arm", "hand" or "glove" in its name. Games keep the same
  arms under many names; you get each look once.
- **From exported models** it reads `.semodel`, `.cast` and `XMODEL_EXPORT` files. The pictures are found beside the
  model, in the folders the exporter made for them, or in the game's archives if those are in the picked folder. All
  parts of the model are drawn solid, because these files don't say which are cut out or see-through.
- **Moving gloves** work as moving camos do: replace an exported colour picture by an animated `.gif` of the same name,
  or put a settings file beside it.

A model needs both arms, with at least three fingers on each hand (the thumb counts).

## In the game

Both need the game's native renderer (F2 > VIDEO > Renderer), which is on unless you turned it off.
**F2 > GAME > Camos** has:

| Row | What it does | Setting |
|---|---|---|
| Player (multiplayer) | Whose choices the rows below are. Each split-screen player has their own. | |
| Camos on the guns | All camos on or off. | `cod3_camo` |
| All guns, and one row for each gun you have held | The camo of every gun, or of this gun: the same as all guns, none, or its own. | `cod3_camo_choices` |
| Camo strength | How strongly the camo covers the gun. | `cod3_camo_strength` |
| Other arms and gloves | All worn arms on or off. | `cod3_gloves_on` |
| All guns, and one row for each gun you have held | The same for the arms you wear while you hold the gun. | `cod3_glove_choices` |
| Motion speed | How fast moving camos and gloves move, 0% (still) to 400%. | `cod3_camo_crawl` |
| Largest size | The largest side a picture is used at. | `cod3_camo_largest_side` |
| Look again (one for camos, one for arms) | Reads the list again after you added or removed something. | |

Two more settings have no row: `cod3_camo_cache_mb` (128) and `cod3_glove_cache_mb` (64) say how many megabytes of video
memory pictures may keep that nobody on screen wears, so that switching back to them is instant.

The settings `cod3_arms` and `cod3_gloves` of older builds are gone; the rows above replace them.

## When something is missing

The setup tool's **Log** page has a line for every file that was left out, and the game's log one for every file it
refuses. The usual reasons:

| It says | What it means |
|---|---|
| "No camos found there" | No picture's name says "camo". If the folder holds only camos, use **Add a camo pack...** |
| "packed in a way this tool doesn't open" | Export the files first: [Which game gives what](#which-game-gives-what). |
| "a black colour map and no specular map" | The picture is all black and would turn the gun black. |
| "not used by the camo pass" | The camo was made; its bump, gloss or mask pictures have no use on a gun. |
| "another drive" | An import stays on the drive of the folder you picked. Pick the folder on the other drive too. |
| "drawn in one plain colour" | The arms' colour picture wasn't found, or is of a kind the tool doesn't read. |
| "looks the same as" | The game has these arms under another name too, and they were made already. |
| "the drive is full" | What was made until then is kept and works. |

In the game's log, `cod3: camo: ... loaded: 4096 x 4096 ...` means that the camo is on the graphics card at that size, and
`cod3: gloves: player 1: springfield wears ...` that a choice is on the screen.

## Without a window

Run these in the `COD_3_WAW_Setup-tool` folder. `GAME` is the output folder you built the game into:

```
python -m c3w.converters camos  import  FOLDER_OR_FILE...  GAME  [--every-picture]
python -m c3w.converters gloves import  FOLDER_OR_FILE...  GAME  [--every-model]
python -m c3w.converters camos  list    GAME
python -m c3w.converters gloves remove  GAME  ID...
python -m c3w.converters models list    FOLDER_OR_FILE...
```

`--every-picture` is what **Add a camo pack** does and `--every-model` what **Add model files** does. `models list` shows
which models a folder holds without making anything.

## Limits

- A picture's side: 8192 pixels. A moving camo: 128 frames; a longer or larger `.gif` keeps evenly spread ones.
- One pair of arms: 16 parts with 65,535 corners each.
- One import: 65,536 camos.
- A camo covers most of a gun, not every part: the wooden front of the Springfield, for one, keeps its own look.
- Guns, props and characters can't be converted yet. The tool already reads their models (`models list`); turning them
  into something the game can use is not made yet.
