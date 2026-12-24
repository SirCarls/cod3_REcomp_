# Camos and first-person arms: files, readers and findings

For people who change the code. How to use the converter is in [CONVERTERS.md](../CONVERTERS.md).

Everything here was read from game files on our own disks or worked out by us, unless it names a source. No code of
another project is in the converter or in the game's camo and glove classes.

## The trip of a camo and of a pair of arms

```
player's folder -> sources/ -> pictures/ -> camos/  -> <game>/data/cod3/camos/<id>.c3camo   -> game/camo/   -> renderer
                            -> models/   -> gloves/ -> <game>/data/cod3/arms/<id>.c3arms    -> game/gloves/ -> renderer
                                                       <game>/data/cod3/arms/<id>/<picture>.c3camo
```

**The setup tool's side** is Python and uses nothing but its standard library: `COD_3_WAW_Setup-tool/c3w/converters/`.

| Folder | Its job |
|---|---|
| `sources/` | Finds files: folders, `.iwd`, `.pk3` and `.zip` archives, `.xpak`; knows the games by their programs. |
| `pictures/` | Reads pictures and keeps them as the game stores them. `readers/` has one class for each kind of file. |
| `models/` | One shared `Model` in memory. `readers/` reads exported files, `first_games/` and `fast_files/` the games' own. |
| `camos/` | Groups pictures into camos, makes them move, writes `.c3camo`. |
| `gloves/` | Finds the joints of a pair of arms, brings it within the game's limits, writes `.c3arms`. |

The page in the window is `c3w/gui_camos_gloves.py`; what it does without a window is in `c3w/camos_gloves.py`.

**The game's side** is C++: `COD_3_WAW_Setup-tool/recomp/src/game/`.

| Folder | Its job |
|---|---|
| `camo/` | Reads `.c3camo` files on a thread of its own, prepares every level, keeps the ones on screen as textures, moves them by real time. `CamoSystem` is the whole of it. |
| `gloves/` | Reads `.c3arms` files, finds the arms in the game's skeleton, lays the worn arms on it and moves them with it. `GlovesSystem` is the whole of it. |
| `ngl_camo`, `ngl_gloves` | The doors: the only files that join these classes to the game's settings, clock and renderer. |

The classes know nothing of the game or the renderer, so both folders have a `tests/` program that runs on its own.

## Our files

All numbers are little-endian. The game trusts none of these files: it checks every count, size, number and name before
it uses it, and the two checksums. The setup tool keeps the same limits (`safety_limits.py`, `arms_limits.py`), and the
tests of both sides read each other's files.

### index.tsv

The list the F2 menu shows, one line for each camo or pair of arms, its columns divided by tabs.

| Folder | Columns |
|---|---|
| `data/cod3/camos/` | id, name, maps, size, checksum, how it moves |
| `data/cod3/arms/` | id, name, corners, triangles, pictures |

A camo's id is `camo_` and 12 digits made from where it came from: the picked folder's name, the place in it, and the
camo's name. So the same import replaces its camos and another pack doesn't. A pair's id is the model's name and 8 digits
made from its shape.

### .c3camo

| At | What |
|---|---|
| 0 | `C3CAMO1` and a zero byte |
| 8 | version, header bytes (64), rows in the table, 0 |
| 24 | crawl to the right and downwards (pattern widths a second), scale, flip book frames a second: four floats |
| 40 | data bytes, checksum (CRC-32) of the data |
| 48 | flip book frames |
| 52 | the colour map's mean: red and green, then blue, 16 bits each |
| 60 | checksum of all of this and the table |
| 64 | the table, 32 bytes a row: kind (1 colour, 2 specular, 3 environment), pixel format, width, height, levels, place in the data, bytes, frame |
| then | each row's levels, the full-size one first |

Limits: a side of 8192, 96 MB for one map, 288 MB for the file, 128 frames.

The version is the lowest that can hold the camo: 1 for BC1, BC2, BC3 and plain pixels up to 4096 a side; 2 when a map
is BC7; 3 for anything larger and for flip books. Only version 3 carries the mean.

### .c3arms

| At | What |
|---|---|
| 0 | `C3ARMS2` and a zero byte |
| 8 | surfaces, corners, triangle corners, bytes behind the header, their checksum (CRC-32) |
| 28 | name, 36 bytes |
| 64 | 36 joints of 16 bytes: 1 when the arms have it, then its place at rest |
| then | each surface: its head, its corners, its triangles |

| Part of a surface | What |
|---|---|
| head, 208 bytes | colour, normal and specular picture (64 bytes each, a file name or empty), look (0 solid, 1 cut out, 2 see-through), 1 when seen from both sides, corners, triangles |
| corner, 52 bytes | place, normal, picture place (u, v), four joints (a byte each), their four shares |
| triangle | three 16-bit corner numbers, counter-clockwise seen from the front |

Joints: 0 to 17 are the left arm, 18 to 35 the right one. In an arm: shoulder, elbow, wrist, then three of each finger
from the hand outwards: thumb, index, middle, ring, little. Limits: 16 surfaces with 65,535 corners and 196,605
triangles each, 32 MB for the file.

## Pictures

`.dds`, `.tga`, `.bmp`, `.png` and `.gif` are common formats. Block-compressed pictures (BC1, BC2, BC3, BC7) go into our
file as they are, at full size with all their levels. Everything else is stored as plain pixels.

**.iwi** is the games' own. All versions keep their levels smallest first, so the full-size level is the end of the file.

| Version | Games | Header |
|---|---|---|
| 5 | Call of Duty 2 | 28 bytes |
| 6 | Call of Duty 4, World at War | 28 bytes |
| 8 | Modern Warfare 2 and 3 | 32 bytes |
| 13 | Black Ops | 48 bytes |
| 27 | Black Ops II | 64 bytes |

**.xpak** is where the mod tools of Black Ops III keep pictures; `sources/xpak_file.py` has the layout. A compressed
block is refused; the mods we have hold none.

**A normal map** of any of these games keeps how far a spot leans to the right in alpha and how far down in green. One
that was saved as a common picture has the first in red; `NormalMap` puts it where the game looks.

## Models

A `Model` holds bones, surfaces and materials, whatever file it is from. Games and exporters differ in which way round
a triangle's corners run; `ArmsFitter` tells by the corners' normals and turns the triangles when it has to. Readers
so far:

| Files | Class |
|---|---|
| `.semodel`, `.cast`, `.xmodel_export` | `models/readers/` |
| `xmodel`, `xmodelparts`, `xmodelsurfs` of Call of Duty, United Offensive (version 14) and Call of Duty 2 (version 20) | `models/first_games/` |
| fast files (`.ff`) of Call of Duty 4 (version 5), World at War (387), Modern Warfare 2 (276), Black Ops (473) and Modern Warfare 3 (1), those with a signature too | `models/fast_files/` |

### The first games

- The first number of a model file is its version. A turn is three 16-bit numbers, 32768 times too large; the fourth
  part follows from them and is never below 0.
- A corner is stored as seen from the joint that moves it, once for each joint that does.
- **First-person arms have no joint places.** Every joint is at 0, 0, 0 in its parent, because the game takes the places
  from the animation it plays. So the tool reads the first-person animations (`xanim`) too and uses the place that most
  of them give a joint. Corners that several joints share prove it: with the right places each joint puts them at the
  same spot.
- In Call of Duty 2 a material is a file: the number of its pictures is at 0x34, the place of the list at 0x3C. In the
  first game a material is the picture's name.

### Fast files

12 bytes (`IWffu100` or `IWff0100`, version), then one zlib stream: the zone. It is the game's memory written out, one
thing behind the other, without a list of places. So the reader looks for what a model's head looks like and checks
everything behind it.

Modern Warfare 2 and 3 have 9 more bytes before the stream, the time the file was made. Their `IWff0100` files are also
signed: first a block of 8,192 bytes with the signature, then before every 256 blocks one with check sums. The reader
leaves these blocks out.

| Bytes of one | Call of Duty 4 | World at War | Modern Warfare 2 | Black Ops | Modern Warfare 3 |
|---|---|---|---|---|---|
| model | 220 | 228 | 304 | 252 | 308 |
| surface | 56 | 64 | 64 | 68 | 68 |
| corner | 32 | 32 | 32 | 32 | 32 |
| material | 80 | 112 | 96 | 192 | 104 |

- **A pointer** is 0 for nothing; `FFFFFFFF` when the thing follows; `FFFFFFFE` when it follows and its address is kept
  for later; anything else is the address of something written earlier: block in the top 3 bits, place + 1 in the rest
  (in Call of Duty 4 and Modern Warfare 2 and 3 the top 4 bits).
- **Blocks.** World at War and Black Ops keep all of a model in one block of memory. The other three have blocks of their
  own for corners and for triangles. In Modern Warfare 2 and 3 a model's surfaces are a set for each distance.
- **Addresses.** The file doesn't say where in memory a model is. `MemoryPlan` works out how far apart everything in a
  model is, and `SharedPartFinder` finds the one start that puts all of a model's addresses on the right things.
- **Corners** have their picture place as two half floats, v first, and their normal packed into 32 bits.
- **What a picture is for** is a number made from a word: for each letter `33 * number ^ (letter | 0x20)`. World at War
  has `colorMap` (`a0ab1041`), `normalMap` (`59d30d0f`) and `specularMap` (`34ecccb3`); Black Ops `Diffuse_MapSampler`
  (`25d709f9`), `Normal_Map` (`942cbff0`) and `Specular_Map` (`d28c20cc`). A detail map has a word of its own.
- **How a material is drawn** is in its states: bits `0700` blend (see-through), `0800` means that alpha cuts nothing
  away, `C000` which side is left out (`4000`: none). Most of the game's ways of drawing name one state; that is the one
  the material has in the light.

`models/fast_files/zone_format.py` has every number. The names of the parts follow OpenAssetTools' description.

## How worn arms move with the game's skeleton

The game's bones have no names, and the campaign's arms (55 bones) and the multiplayer's (64) are numbered differently.
So nothing goes by number:

1. `GameArmFinder` finds two arms by their shape: a hand is a bone with fingers, a finger a chain without a branch.
2. `HandFit` lays each worn hand on each of the game's hands at rest and keeps the pair that fits: this is also how left
   and right are told apart. The palm goes by its length and width, then each finger bone by bone.
3. `JointPairing` pairs the joints of a finger with the game's bones by how far from the wrist they bend. The
   multiplayer's fingers have two bones, those of other games three joints.
4. The forearm follows the bones that turn its skin along with the hand, where the skeleton has them (the campaign has
   three an arm). Without them it follows the forearm bone.
5. From then on `ArmsMover` moves every corner with the bones as they stand in the picture being drawn. It reads no
   clock and keeps nothing from the picture before, so the arms are the same at any frame rate.

All of this uses only plus, minus, times, divided by and square roots, so every processor gets the same result.

Measured in 4,003 recorded poses of the campaign's arms (aim, fire, reload, throw, hit, run):

| | |
|---|---|
| Worn forearms against the game's own, on average | 0.10 (left) and 0.13 (right) of the game's units; the forearm is 6.61 long |
| The same with the forearm bone alone | 1.34 |
| Thickness of the worn fingers against the game's own | 0.91 to 1.14 times |

## What each reader was checked on

"Tests" are files that this project's own tests make by the same description of the format. They find mistakes in the
code, but not a misunderstanding of the format.

| Reader | Checked on | Result |
|---|---|---|
| `.iwi` version 5 | every picture in Call of Duty 2's archives | 4,852 read; 31 cube maps and 25 in a format of the engine's own refused |
| `.iwi` version 6 | every picture in World at War's archives | 9,260 read; 20 cube maps and 51 in a format of the engine's own refused |
| | every picture in Call of Duty 4's archives | 6,460 read; 48 cube maps and 25 in a format of the engine's own refused |
| `.iwi` version 8 | seven of Modern Warfare 2's archives | 5,822 read; 20 cube maps and 14 in a format of the engine's own refused |
| | four of Modern Warfare 3's archives | 5,343 read; 9 cube maps and 6 in a format of the engine's own refused |
| `.iwi` version 13 | every picture in Black Ops' archives | 21,519 read; 51 cube and volume maps and 13 in a format of the engine's own refused |
| `.iwi` version 27 | tests only | |
| `.dds`, `.tga` | every picture of United Offensive's `Main` (3,477) | all read |
| `.gif` | 262 made files, moving ones among them, against the library Pillow | the same pixels and times |
| `.xpak` | the camos of two Black Ops III mods (227) | 198 read; the others are black pictures without a specular map |
| Call of Duty 2's models | all 1,533 | read to the last byte |
| United Offensive's models | all 1,864 | read to the last byte |
| Call of Duty's models | its first-person arms | 16 pairs, all it has |
| `.xmodel_export` | all 179 of World at War's mod tools | read |
| World at War's fast files | six arms against the mod tools' exports of them | the same, triangle by triangle |
| Black Ops' fast files | 64 arms: joints, normals, materials and pictures looked at | 49 different pairs |
| Call of Duty 4's fast files | 6 of them, with 5 models of arms | 3 different pairs, looked at with their pictures; 1 not whole in these files |
| Modern Warfare 2's fast files | 10 of them, with 10 models of arms | 7 different pairs, looked at with their pictures; 1 not whole in these files |
| Modern Warfare 3's fast files | 4 of them, with 3 models of arms | 3 different pairs; the wrist computer of one has no picture in these files |
| `.semodel`, `.cast` | tests only | written from their authors' descriptions |
| our `.c3camo` and `.c3arms` | 13 real pairs of arms and all made camos, written by the tool and read by the game's classes | the same |

Whole games on 2026-12-22: World at War gives 11 pairs of arms, Black Ops 49, Call of Duty 2 8, United Offensive 16.
Black Ops gives its 23 gun camos, Call of Duty 4 its 5, Modern Warfare 2 9 and Modern Warfare 3 20.

## Causes found, and what was changed

| What was wrong | Cause and evidence | Why the change removes it |
|---|---|---|
| Camos were not sharp | The game's old reader turned every camo into plain pixels and shrank it to 1024 to save memory (`kSide = 1024`); the old tool had thrown away every level above 2048. | Nothing shrinks a camo any more. Compressed blocks go to the graphics card as they are, which takes a quarter to an eighth of the memory, and only camos on screen are loaded. |
| Fingers bent one joint too far out | Other games count a finger's bones from the knuckle (0) to the tip (3). The old code paired 0, 2 and 3 with the three joints. | Joints are counted along the bones and paired by how far from the wrist they bend. No numbers are used. |
| A forearm turned away from its hand | The game's forearm skin never follows the forearm bone, but three bones that share the hand's turn: found in the recorded corners. | The worn forearm follows the same three bones. |
| Arms of the first games fell together at one point | Their model files hold no joint places; the animations do. | The places are read from the animations. |
| Camos of one pack replaced another's | A camo's id was made from its place in the picked folder alone, so two packs with the same places had the same ids. | The picked folder's name is part of the id. |
| A whole game gave uniforms and menus as camos | Every picture with "camo" in its name was taken: 106 in Black Ops, only 23 of them gun camos. | In a game's archives the name has to begin with the camo word. |
| The sleeves of some arms of Modern Warfare 2 had no picture | A fast file names a picture once; after that it only has the address of the first one. The sleeve's pictures are the glove's, and that address fitted the arms before it just as well, so neither was taken. | An address that a model has itself, and that no earlier model can reach, counts as its own. In 12 real files this found 1,774 more materials and pictures. Another file names 122 of them too, and all of those agree. |
| Nets and menu pictures were offered as camos | `camo_net_col` and `weapon_camo_menu_desert` begin with the camo word. | A name that goes on with "net" or "menu" is no gun's camo. |
| Netting and glass were solid sheets | The way a material is drawn was not read. | It is read from the material's states. |

## What is not covered

- A model whose joints or triangles are an earlier model's is left out when that one isn't found in the same fast file.
  The same arms are nearly always whole in another level's file, so pick the whole game folder and not one file.
- Newer games are encrypted or packed. The project ships no keys, so their files have to be exported.
- BC1, BC2 and BC3 pictures may differ by a hair between graphics cards, because each maker unpacks these blocks in its
  own way. `cod3_camo_cpu_blocks` unpacks them on the processor instead, the same everywhere.
- The mean of a large compressed colour map is taken from a sample of its blocks (within about 0.3%).
- A sheet of frames can only be cut where its blocks end, every 4 pixels.
- Exported models don't say how a material is drawn, so all of it is solid.
- Shine pictures that pack several things into one (as some later games do) are left out; the arms are then drawn without
  shine.
- Picking the same pack one folder higher or lower makes its camos a second time.
- A gun just switched to counts for its own choice of arms from the next picture on, where the game draws the arms first.

## Adding another kind of model

`models/` is the ground floor for weapons, props and characters. Nothing converts them yet.

- **Another file format:** write a reader that returns a `Model` and add it to `ModelReader` (one file, one model) or to
  `ModelFinder` (a game's own files). Every converter can use it at once.
- **Another use for models:** write a converter beside `gloves/`: a `Converter` that asks `ModelFinder` for the models it
  wants, and an `AssetLibrary` for its folder in the game. The list, the report, cancelling and full drives come with
  those two classes.

## Tests

```
cd COD_3_WAW_Setup-tool
python -m unittest discover -s tests -p "test_converters*.py"        the converters
python -m unittest discover -s tests -p "test_camos_gloves.py"       the page, without its window
cmake -S recomp/src/game/camo/tests   -B build/camo-tests   && cmake --build build/camo-tests   && build/camo-tests/camo_tests
cmake -S recomp/src/game/gloves/tests -B build/gloves-tests && cmake --build build/gloves-tests && build/gloves-tests/gloves_tests
```

`-DGLOVES_TESTS_CHECKED=ON` adds the compiler's memory checks and `-DGLOVES_TESTS_THREAD_CHECKED=ON` its thread checks;
the camo tests have the same two with `CAMO`.

## Sources

| Source | What it was used for |
|---|---|
| [io_model_semodel](https://github.com/dtzxporter/io_model_semodel) by dtzxporter | the description of `.semodel` |
| [cast](https://github.com/dtzxporter/cast) by dtzxporter | the description of `.cast` |
| [OpenAssetTools](https://github.com/Laupetin/OpenAssetTools) | the names of the parts of World at War's and Black Ops' structures |
| [Greyhound](https://github.com/Scobalula/Greyhound) | the program names of games we don't have, and what it exports |
| GIF89a specification (CompuServe, 1990) | `.gif` |
| Direct3D 11 documentation (Microsoft) | the block formats BC1 to BC7 |
| Call of Duty: World at War mod tools | what `.xmodel_export` looks like |
