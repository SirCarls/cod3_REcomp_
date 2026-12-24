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
| `sources/` | Finds files: folders, `.iwd`, `.pk3`, `.zip`, `.rar` and `.7z` archives, `.xpak`; knows the games by their programs. |
| `pictures/` | Reads pictures and keeps them as the game stores them. `readers/` has one class for each kind of file. |
| `models/` | One shared `Model` in memory. `readers/` reads exported files, `first_games/` and `fast_files/` the games' own. |
| `camos/` | Groups pictures into camos, makes them move, writes `.c3camo`. |
| `gloves/` | Finds the joints of a pair of arms, brings it within the game's limits, writes `.c3arms`; puts a pack's skins on arms that are there (`GloveSkin`). |

`one_press.py` is what the page's one button does: it goes through the player's list of places (`sources/source_list.py`,
kept in `<game>/data/cod3/camo_and_glove_sources.json`), skips those whose files are as they were (`SourceStamp`: names,
sizes and times), makes gloves first, so that a pack's skins find their arms in whichever place these are, and camos
after. A place that was stopped, lacked 7-Zip or has skins that wait for their arms is tried again the next time. When the
converters learn to make more of the same files, raise `SourceStamp.CONVERTERS`, or nobody's old places are gone through
again.

What may be something else (`CamoSet.doubt`, `FoundModel.doubt`: the reason, in words for the player) is converted as well,
but laid on a shelf, `unsure_shelf.py`: `<game>/data/cod3/unsure/camos` and `.../arms`, built as the game's own folders are,
with `notes.json` (id and reason) and a small picture of each (`pictures/thumbnail.py`). The game doesn't look there.
**Add** writes the game's list first and then moves the files over. A shelf ends at 10,000 things or 2 GB; what doesn't fit
is named in the log.

The page in the window is `c3w/gui_camos_gloves.py`; what it does without a window is in `c3w/camos_gloves.py`.
`c3w/seven_zip.py` runs 7-Zip and belongs to the whole setup tool, and `c3w/setup_tool_seven_zip.py` decides which one:
the computer's own if it opens `.rar` files, else the official one, downloaded after the player agreed.

7-Zip goes through a whole `.rar` each time it is started, for the list of its files lies spread over it. So
`UnpackedFiles` starts it once for all the files an import needs and takes them in the archive's order.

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
made from its shape. A skin's id is `skin_`, whose arms it is for, and 12 digits made from its place in the pack.

### .c3camo

| At | What |
|---|---|
| 0 | `C3CAMO1` and a zero byte |
| 8 | version, header bytes (64, in version 4 80), rows in the table, 0 |
| 24 | crawl to the right and downwards (pattern widths a second), scale, flip book frames a second: four floats |
| 40 | data bytes, checksum (CRC-32) of the data |
| 48 | flip book frames |
| 52 | the colour map's mean: red and green, then blue, 16 bits each |
| 60 | checksum of the 60 bytes before it, and of everything behind it up to the table's end |
| 64 | version 4 only: how fast the glow's two copies slide, right and down each: four floats |
| 64, in version 4 80 | the table, 32 bytes a row: kind (1 colour, 2 specular, 3 environment, 4 glow), pixel format, width, height, levels, place in the data, bytes, frame |
| then | each row's levels, the full-size one first |

Limits: a side of 8192, 96 MB for one map, 288 MB for the file, 128 frames.

The version is the lowest that can hold the camo: 1 for BC1, BC2, BC3 and plain pixels up to 4096 a side; 2 when a map
is BC7; 3 for anything larger and for flip books; 4 for a camo with a glow. Versions 3 and 4 carry the mean.

What the four maps mean is what Black Ops keeps in the pictures of its camos:

| Map | Its colours | Its alpha |
|---|---|---|
| colour | what the light falls on | with a glow: 1 where the colour covers it, 0 where the glow shows through |
| specular | the colour of the shine | how blurred the mirrored light is: 0 a mirror, 1 an even shine |
| environment | the shine is multiplied by it | how much light reaches the colour map |
| glow | light of its own | |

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

**.vpk, .vtf, .vtex_c** are Valve's. An archive of `.vpk` is checked against the CRC-32 its list gives for each file.
`.vtf` (the first Source engine) is read in versions 7.0 to 7.5, still and moving; normal maps, cube maps and volumes are
refused. `.vtex_c` (the second) is read with its levels plain or packed with LZ4, in BC1, BC3, BC7, RGBA, BGRA and grey.

**A weapon finish** of Counter-Strike is often not a picture of what is seen: its pattern only says where which of four
colours goes. Such a camo keeps the pattern as it is, at full size, and the four colours beside it, in a version 5 file
(`camos/camo_file.py` has the layout). The first colour lies under everything; the pattern's red, green and blue then say
how much of the second, third and fourth is laid over it, one after another. Finishes that are painted to fit one gun
(custom paint, gunsmith), heat treated ones and glove finishes are left out, and the log says which and why. No camo is
made with a seed or wear. **The game does not read version 5 yet, so this is switched off.**

**.xpak** is where the mod tools of Black Ops III keep pictures; `sources/xpak_file.py` has the layout. A compressed
block is refused; the mods we have hold none.

An `.iwi` or `.xpak` of a version that isn't listed is read too when one known layout fits all its numbers (its own
size, its format, the bytes its picture needs). Else the log says which version it is and what to do.

**A normal map** of any of these games keeps how far a spot leans to the right in alpha and how far down in green. One
that was saved as a common picture has the first in red; `NormalMap` puts it where the game looks.

## How a camo is drawn

The renderer paints the gun before the light falls on it (`ngl_vk/shaders/camo_paint.glsl`, `src/scene/camo_paint.h`).
The sums are those of Black Ops, for whose guns nearly all camo packs are made. They add up light, so they work with
squared colours:

```
colour's light  = (arriving light x colour)^2 x env.a
shine's light   = around^2 x mirror^2 x 0.6 x (s^2 + (1 - s^2) x f) x env.rgb
f               = (1 - N.V)^3 / (3.5 x specular.a + 1)
pixel           = sqrt(colour's light + shine's light)
```

`s` is the specular map's colour, `around` the light at the gun from all sides, `mirror` the game's own reflection cube
over its mean, blurred by `specular.a`. 0.6 is what Black Ops' own reflections give a mirror, against the light at the gun.
An environment map that a camo doesn't bring is the even one that nearly all packs ship (200 of 255).

- **A camo with a specular map** takes the place of the gun's own colour and shine. The gun keeps its bumps.
- **A camo without one** is paint. It keeps the gun's own shine, and the gun's own colour map over its surroundings, which
  is its scratches, seams and letters.
- **A glow** is laid over itself: the pixel is `glow(at - slide 1) x glow(at - slide 2)` where the colour map's alpha is 0.
  No light falls on it. The usual speeds, (0.02, 0.12) and (0.24, 0.06), are those of the moving set that camo packs share.
- **Gloves** slide and glow in the same way.

A gun with a camo needs a graphics card that takes eight sets of textures in one draw, and one picture can show 64
different camos. Beyond that a gun keeps its own look.

### Picture packs

Black Ops II keeps the pixels of its pictures in packs beside its level files (`.ipak`), which aren't locked.
`pictures/packs/picture_pack.py` describes the layout and reads them, `lzo_block.py` unpacks what is packed in them. A
pack has no names, only a number made of each name, so the names come from the level files. What is in it is a whole
`.iwi` file.

## Models

A `Model` holds bones, surfaces and materials, whatever file it is from. Games and exporters differ in which way round
a triangle's corners run; `ArmsFitter` tells by the corners' normals and turns the triangles when it has to. Readers
so far:

| Files | Class |
|---|---|
| `.semodel`, `.cast`, `.xmodel_export` | `models/readers/` |
| `xmodel`, `xmodelparts`, `xmodelsurfs` of Call of Duty, United Offensive (version 14) and Call of Duty 2 (version 20) | `models/first_games/` |
| fast files (`.ff`) of Call of Duty 4 (version 5), World at War (387), Modern Warfare 2 (276), Black Ops (473) and Modern Warfare 3 (1), those with a signature too | `models/fast_files/` |
| fast files of the Xbox 360's Call of Duty 4 (version 1), World at War (387) and Modern Warfare 2 (269) | `models/fast_files/` |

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

`tables/fast_files.json` has every number. The names of the parts follow OpenAssetTools' description.

### Fast files of the Xbox 360

Their numbers have the highest byte first, and the same row of `tables/fast_files.json` that says so (`byte_order`) says
what else is another way: `system`, `file_head`, `directions`, `chip_head` and `chip_texture`. What stays the same is read
by the same classes.

| | Call of Duty 4 | World at War | Modern Warfare 2 |
|---|---|---|---|
| Before the stream | the version | the version | the version, the time, the languages, and the list of picture parts (three numbers each: file, start, end) |
| Pixels | with the picture, or late | with the picture, or late | with the picture, or in parts |
| The larger size | `highmip/<name>.hi`, also in `h0`, `h1` or `0` to `3` below it | the same | a later part |

- **Directions** have 10 bits for each of right, up and forwards (`directions`), not the PC's bytes.
- **Pictures are in the level file**, not in an archive beside it: the sizes, the graphics chip's own description of the
  texture (`chip_texture`, six words, read by `pictures/xbox_360`), then the pixels. In Call of Duty 4 and World at War
  these six words have the lowest byte first, unlike all else in the file. `TextureHead` takes the order that gives the
  size the picture has.
- **Pictures without a name.** Where an earlier thing has the same name, a picture only has that name's address. It is
  found by how its structure starts, for its pixels lie among the others'.
- **Late pixels** all lie at the very end of the zone, in the order of their pictures, each on a boundary of 4096 bytes in
  the memory block for them. `ZonePictures` finds every picture first and gives out the end only when the sizes add up to
  that block exactly. If they don't, those pictures are left out rather than shown wrong, and the log says so.
- **Parts.** A picture of Modern Warfare 2 names four parts, small to large, each a zlib stream of its own. File 0 is the
  fast file itself, any other number `imagefile<number>.pak`.
- **A `.hi` file** has nothing but pixels: the same picture twice as wide and high.
- The converter takes the largest size it can reach. `ConsolePicture` tries the `.hi` file, then the parts from large to
  small, then the pixels in the level.

Those of Call of Duty 2 are built otherwise and aren't read yet, those of Modern Warfare 3 are packed with a method the
tool doesn't unpack, and those of Black Ops and later are locked. For all of these the log names the PC version.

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

**Valve's files.** `.vpk` archives and `.vtf` pictures were tried on a real Left 4 Dead 2 (three lists of files; all 758
pictures of one part: 697 read, 56 normal maps, 4 cube maps and 1 distortion map refused). The readers for
Counter-Strike's list of items, its packed settings (KV3), `.vtex_c` and LZ4 have only been run on files that the tests
make; nobody has pointed them at a real Counter-Strike.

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
| `.iwi` version 27, `.ipak` | 934 of the 35,947 pictures in Black Ops II's 26 packs, up to 40 of each | all came out whole; 196 of them are bumps in two channels, which only arms use |
| `.dds`, `.tga` | every picture of United Offensive's `Main` (3,477) | all read |
| `.gif` | 262 made files, moving ones among them, against the library Pillow | the same pixels and times |
| `.xpak` | the camos of two Black Ops III mods (227) | 198 with colours; the others are black pictures without a specular map, which make the gun black |
| Call of Duty 2's models | all 1,533 | read to the last byte |
| United Offensive's models | all 1,864 | read to the last byte |
| Call of Duty's models | its first-person arms | 16 pairs, all it has |
| `.xmodel_export` | all 179 of World at War's mod tools | read |
| World at War's fast files | six arms against the mod tools' exports of them | the same, triangle by triangle |
| Black Ops' fast files | 64 arms: joints, normals, materials and pictures looked at | 49 different pairs |
| Call of Duty 4's fast files | 6 of them, with 5 models of arms | 3 different pairs, looked at with their pictures; 1 not whole in these files |
| Call of Duty 4's fast files of the Xbox 360 | the whole disc: 60 level files, 2,480 larger pictures | all 11 models of a player's own arms, as 10 different pairs with their pictures, and all 5 camos; nothing wrong among them. 2 models of arms on a rope and 7 pictures of nets, of one rifle's own paint and of a vehicle are doubted |
| World at War's fast files of the Xbox 360 | the whole disc: 67 level files | 11 pairs of arms, as many as the PC version gives, with 2 more models the same as others; 7 models of the same arms called `..._player` are doubted and shown, and 254 models of soldiers' limbs refused; no gun camos, as the game has none |
| Black Ops II for the PC, through OpenAssetTools and its picture packs | the whole game, its 166 camo lists | 79 pairs of arms; 41 camos, one for every pattern that the lists name, no plain colour among them; 63 more pictures named like camos are doubted and shown, gold and diamond among them |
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
| A camo's own colour and its shine were lost | The old camo pass multiplied the gun's finished pixel by the camo over the camo's mean. That leaves the pattern and takes the colour away, and the specular and environment maps were never drawn. | The camo is painted on before the light, with all of its maps. |
| 32 of 700 camos of a real pack were refused | They have their colour only in the specular map, as Black Ops' gold has. | That map is drawn now. |
| A moving Pack-a-Punch camo slid as a whole | Its glow was taken for the camo. In Black Ops the colour map stands still and the glow slides behind it, twice, at two speeds. | The glow is a map of its own. |
| A large camo pack was cut short | The tool and the game stopped at 4,096 camos. | Both take 65,536. |
| The sleeves of some arms of Modern Warfare 2 had no picture | A fast file names a picture once; after that it only has the address of the first one. The sleeve's pictures are the glove's, and that address fitted the arms before it just as well, so neither was taken. | An address that a model has itself, and that no earlier model can reach, counts as its own. In 12 real files this found 1,774 more materials and pictures. Another file names 122 of them too, and all of those agree. |
| Nets and menu pictures were offered as camos | `camo_net_col` and `weapon_camo_menu_desert` begin with the camo word. | A name that goes on with "net" or "menu" is no gun's camo. |
| Netting and glass were solid sheets | The way a material is drawn was not read. | It is read from the material's states. |

## What is not covered

- A model whose joints or triangles are an earlier model's is left out when that one isn't found in the same fast file.
  The same arms are nearly always whole in another level's file, so pick the whole game folder and not one file.
- Newer games are encrypted or packed. The project ships no keys, so their files have to be exported.
- Games after Black Ops III are not supported: no ripper is started for them. Black Ops 4 has none here:
  atian-cod-tools writes camo lists as text and no pictures, and did not open the Battle.net install (cause not proven).
- Black Ops II's gold and diamond camos swap a gun's whole material, so they stay among the doubted pictures, to be
  picked by hand: which picture is seen as the camo is decided in the game's shader, which isn't read.
- BC1, BC2 and BC3 pictures may differ by a hair between graphics cards, because each maker unpacks these blocks in its
  own way. `cod3_camo_cpu_blocks` unpacks them on the processor instead, the same everywhere.
- The mean of a large compressed colour map is taken from a sample of its blocks (within about 0.3%).
- A sheet of frames can only be cut where its blocks end, every 4 pixels.
- Exported models don't say how a material is drawn, so all of it is solid.
- Shine pictures that pack several things into one (as some later games do) are left out; the arms are then drawn without
  shine.
- A gun just switched to counts for its own choice of arms from the next picture on, where the game draws the arms first.

## Other versions, other systems

What differs between games, editions and packs is in `c3w/converters/tables/`, apart from the code. Each file starts
with what it is for.

| Table | What it holds | Read by |
|---|---|---|
| `fast_files.json` | how each game's fast files are laid out: version number, byte order, pointer size, structures | `models/fast_files/zone_format.py` |
| `pictures.json` | `.iwi` layouts and formats, `.xpak` version and words | `iwi_reader.py`, `xpak_file.py`, `xpak_source.py` |
| `names.json` | the words and endings in the names of pictures and joints | `picture_name.py`, `camo_set.py`, `picture_row_name.py`, `arm_bone_name.py` |
| `rippers.json` | which program opens which locked game, and what it calls the game | `rippers/ripper_list.py` |
| `games.json` | the programs a game's folder is known by, the numbers of the Xbox 360 games, and what to tell the player | `sources/known_games.py` |
| `camos.json` | how a moving camo moves when its files don't say | `camos/camo_builder.py` |

- **No list of files, sums or counts is used.** A file is known by its first bytes and its numbers, a camo by the names
  of its pictures.
- **A fast file with an unknown number** is read with every known layout. The one that finds the most whole models is
  taken and the log says so; if none finds any, or two find as many, the file is left out with a message. Checked with
  a changed number on real files of the five games: the right layout found 17 to 597 models, every other one none.
- **A known number with another layout** is not guessed. It needs a row in the table.
- **A new edition with a known layout** needs no change. One with other structure sizes needs a row in the table. A
  console's files need rows of their own (see "Fast files of the Xbox 360"). A 64-bit game's pointers can
  be described (`pointer_bytes`), but no such file has been read yet.
- **Every system gives the same files.** Byte order is always named, never the computer's own. Names are brought to one
  spelling (a Mac may write "é" as two letters), so a pack has the same ids everywhere. Folders are gone through in
  the same order. Nothing needs Wine. The setup tool can download 7-Zip for Windows and Linux; on a Mac it has to be
  installed for `.rar` and `.7z`. No Mac was there to try it on.

## Edge cases

Whatever the files are, a press ends with a message for each thing it couldn't use, never with a crash; every file it
leaves in the game can be read; and the next press makes what is missing. Each row has a test with files of our own. Where
no test file is named, it is `test_converters_edge_cases.py`.

| What differs or goes wrong | What the tool does | Test |
|---|---|---|
| Damaged files of every kind: cut short, changed bytes, huge numbers, a piece missing or twice | Reads what is left or leaves that one file out | `DamagedFilesTest` |
| A damaged file inside a good archive; an archive with a password | Leaves out that file, or says so | `DamagedFilesTest` |
| A `.png` with more than 256 colours in its list; a moving `.gif` so large that two of its frames are more than a camo file may hold | Refused before its pixels are unpacked | `test_converters_damaged_files.py` |
| A model that names a material number of a billion, ties without end, or values that run past their place in the file | Refused at once; nothing of that size is made | `test_converters_damaged_files.py` |
| A `.cast` file whose pieces reach into each other, or that counts in fractions | Refused at once; nothing is read twice | `test_converters_damaged_files.py` |
| Arms with a corner, a direction or a place on their pictures so far out that the game would refuse the whole file | Refused here, with the reason; else they would be in the list and never show | `test_converters_damaged_files.py` |
| A game's list of camos with thousands of lines, or one of many megabytes | Looked up as quickly as a short one; one over 16 MB isn't read | `test_converters_damaged_files.py` |
| A picture left in the folder of a pair of arms that wear none of that name | Passed over | `test_converters_gloves.py` |
| A fault in the tool itself, or too little memory for one thing | Leaves that one out and asks for a report | `DamagedFilesTest` |
| Anything nobody thought of: odd and damaged files, names and folders made at random, the buttons pressed in any order | One rule: the one thing it happened to is left, what was made is kept, one sentence says so; the player's files are never touched | `random_inputs.py` makes them; `test_converters_random_inputs.py` replays what once broke |
| Hundreds of files that can't be used for the same reason, such as clothes for avatars | One line in the log for all of them | `DamagedFilesTest` |
| An unknown picture or model form, an unknown version number | Tries the known layouts, else leaves it out | `test_converters_versions.py` |
| Pictures from 1 x 1 up, long, thin, no power of two; no size, or one that can't be | Every pixel is kept; the impossible ones are refused | `PictureShapesTest` |
| Maps missing, damaged or of different sizes, in all 81 mixtures | Makes the camo if its colours or shine are there | `PictureShapesTest` |
| Names in other alphabets, very long, with line breaks, or reserved on Windows | Shown as they are, without what can't be printed | `PictureShapesTest` |
| Arms with other bone names, more or fewer bones, places that are no numbers | Fitted if the arm's bones are known, else refused | `OtherBonesTest`, `test_converters_gloves.py` |
| Arms with one hand only | No arms for this game, so left out and counted in the log | `OtherBonesTest` |
| A game without the archives that hold its pictures | The arms are made in plain colours, and the log names each picture it couldn't find | `MissingPicturesTest` |
| A game's picture names that end in the channels they keep (`-rgb`, `-gggr` for a normal map, cut short to `-`) | The ending is taken off before the name says which map it is, so a normal map is not taken for a camo | `PictureNameTest` |
| A folder with programs (`.exe`, `.dll`, `.so`) and pictures of its own, such as icons | It is no picture pack: only pictures named as camos are taken | `test_converters_camos.py` |
| A folder, a link, a Windows shortcut or a shortcut to a shortcut dropped onto the page | What it points to goes in; one that leads nowhere or round in a ring is left out and said | `test_converters_dropped_place.py` |
| The same place or pack dropped or added twice | In the pool once, and the page says so | `test_converters_dropped_place.py`, `test_converters_pool_look.py` |
| The part that receives dropped files is missing, damaged or doesn't fit the computer's Python | The page opens with the **Add** buttons and one line that dropping is off | `test_drag_and_drop.py` |
| The same camo from several places | Made once | `test_converters_camos.py`, `NextRunTest` |
| The drive is full or locked, at every single file that is written | Keeps what is made; the next press makes the rest | `DriveTest`, `UnsureTest` |
| Files or a whole drive gone while they are read | Leaves them out and goes on | `DriveTest` |
| Cancel at every moment, then a second press | The same files as without the cancel | `NextRunTest` |
| A place that changed, vanished, came back, or lies inside another | Goes through it again; its old camos stay | `NextRunTest` |
| The game's own converted files are picked | Not taken as a source | `NextRunTest` |
| Two imports into one game at the same time: the setup tool open twice, or its page and the command line | The second ends at once and says why; the lock on `import.lock` is the system's own, so it can't be left behind | `TwoImportsTest` |
| Lists from an older or newer version of the tool, damaged or gone | Keeps lines it doesn't know, makes the rest anew | `OtherLibrariesTest` |
| Camos of a newer version in the game's folder | Left as they are | `OtherLibrariesTest` |
| A list of camos or arms of many megabytes, up to the game's 65,536 lines | Read whole and kept | `OtherLibrariesTest` |
| A list that can't be read (a link, a folder, far too large), or one that is full | Never written over; the press says why and what to do | `OtherLibrariesTest` |
| The tool was closed by force, or the power went, in the middle of a press | The next press removes the half-made files and unpacked folders, and nothing else | `CutOffTest` |
| Two packs or folders with the same name | Told apart by the folder they lie in: "camos (Backups)". Each keeps that name, so both stay in the game | `test_converters_shared_lists.py` |
| The same arms model from two places, with other pictures | The one converted last is there; the log says which place's it takes | `test_converters_gloves.py` |
| **Remove**, **Add** or **Not wanted** while an import is at work, in another window or on the command line | Nothing is changed, and one sentence says why | `test_converters_shared_lists.py` |
| The list of places is damaged | It is set aside as `camo_and_glove_sources.json.damaged` and a new one begun | `test_converters_shared_lists.py` |
| The list of places can't be read, or another window changed it | One that can't be read is not written over; another window's changes are kept | `test_converters_shared_lists.py` |
| A conversion that was cancelled, or camos that were removed | The pool shows what the game really has | `test_converters_shared_lists.py` |
| A folder for the pictures of arms that is a link | Nothing is written through it | `test_converters_gloves.py` |
| Thousands of finds the tool isn't sure of | A list with a search field; as quick for each as with few | `UnsureTest` in `test_camos_gloves.py` |

Finding and opening the player's files, with `test_converters_source_cases.py` where no test file is named:

| What differs or goes wrong | What the tool does | Test |
|---|---|---|
| A name that lies: a `.png` that is a `.jpg` or `.iwi`, a web page or a program saved as `.iwd`, no ending at all | Goes by the file's first bytes; what is something else is named and left out | `LyingNamesTest` |
| A folder called `camo.png`; names in capitals; the same name spelled the Mac's way | Looked into like any other; one camo, not two | `NamesTest`, `test_converters_versions.py` |
| Level files in a language's folder (`zone/german`, `zone/russian`) | Any folder counts | `PlacesTest` |
| A game that is in no list, or the newest version of one that is | Its files are read all the same | `PlacesTest`, `test_converters_versions.py` |
| An empty file, or one that is cut off | Named with a reason, the rest goes on | `DamagedTest` |
| A download that is still running or broke off: `.part`, `.crdownload`, `.!ut`, an empty file beside one of these, Safari's folder, aria2's note | Says once that it isn't all there yet; what is whole beside it is used | `UnfinishedDownloadTest` |
| An archive in an archive in an archive; deeper ones | Looked into; the deeper ones are named | `ArchiveCasesTest`, `test_converters_archives.py` |
| An archive that unpacks to far more than it is (a "bomb"), or to more than it says | Stopped at the limit | `ArchiveCasesTest`, `test_converters_large_archives.py` |
| Names in an archive that lead out of it (`../`, `C:`, `/etc`, `\\server`) | Left out; nothing is written there | `test_converters_archives.py` |
| An archive or disc image in parts: `.part1.rar`, `.r00`, `.7z.001`, `.zip.001`, `.z01`, `.iso.001` | Opened as one, whichever part was picked | `test_converters_archive_parts.py` |
| Parts whose names are spelled in different ways (`Pack.7Z.001` and `pack.7z.002`), on Linux | Opened as one, by links with names of our own | `test_converters_archive_parts.py` |
| One of the parts is missing | The missing one is named; nothing of that archive is read | `test_converters_archive_parts.py` |
| Many damaged files in one `.rar` or `.7z`, or an archive that breaks off | Goes on behind each damaged one for as long as that gives whole files, and ends after four tries that gave none | `test_converters_damaged_files.py` |
| A file in a `.rar` or `.7z` that is larger than the tool reads (512 MB) | That one is left out; the others are read | `test_converters_damaged_files.py` |
| A computer whose own 7-Zip doesn't start | The setup tool offers its own | `test_setup_tool_seven_zip.py` |
| A disc whose lists name far too many files, or names longer than their place | Read up to the limit, or refused | `test_converters_damaged_files.py` |
| A game on Linux whose files end in capitals (`COMMON_MP.FF`, `MP.IPAK`) | The same as in small letters | `test_converters_rippers.py`, `test_converters_picture_packs.py` |
| No 7-Zip on the computer, or one that can't unpack `.rar` | Says how to get one | `test_converters_archives.py` |
| Gloves and camos of one place | Its archives are listed and unpacked once for both | `test_converters_opened_places.py` |
| A game's level files, gigabytes of them | The next one is read while the one before is searched. An error in it is told when it is its turn | `test_converters_files_ahead.py` |
| A disc or a map pack inside an archive that is too large for the memory | Unpacked to the game's disk while it is read, and gone afterwards | `test_converters_large_archives.py` |
| No room on the disk for that | Says how much is needed; makes room by letting go of what was read before | `test_converters_large_archives.py` |
| The power goes out while such a file lies there | The next import into the game removes it | `CutOffTest`, `test_converters_large_archives.py` |
| Discs of the Xbox and Xbox 360 (whole, or only the game's part), DVDs, map packs, add-ons and title updates | Looked into like a folder, whatever they are called | `test_converters_disc_images.py`, `test_converters_disc_sources.py` |
| A disc brings the console's own update along (`$SystemUpdate`) | Passed over without a word: it is no game | `ConsoleSourcesTest` |
| A package in many parts with a `.data` folder (Games on Demand, installed discs) | Read as the disc it is | `test_converters_large_archives.py` |
| One of the parts, or the whole `.data` folder, is missing | Only what lies in that part is lost, and the part is named | `test_converters_large_archives.py` |
| Packages without guns: avatar clothes, themes, profiles, films (the "(World) (4156...)" downloads are avatar clothes) | Passed over, and the log says what they are | `test_converters_large_archives.py` |
| An Xbox 360 game's disc, package, update or unpacked folder | The log says which game it is, and its region, disc and edition (from its `.xex` or its label). When the tool can't open that game's files, it says that the PC version will do | `test_converters_console_games.py` |
| A disc without a program, or with a damaged one; a game in no list | Read all the same | `test_converters_console_games.py` |
| A game's update beside its disc | What is in both is taken from the update, and from the newest when there are several | `test_converters_console_games.py` |
| An update for another region or edition than the disc; two discs of one game | Both are read | `test_converters_console_games.py` |
| The disc and its update are added as two places, in either order, or the update was converted at an earlier press | The update counts all the same | `test_converters_console_games.py` |
| The system's own folders, a trash, or a version store in the picked folder (`$RECYCLE.BIN`, `.Trash-1000`, `.git`) | Passed over | `test_converters_shared_lists.py` |
| A damaged Windows shortcut | Left out and said | `test_converters_dropped_place.py` |
| Links that go round in a circle, Windows' junctions, another drive inside the folder | Not followed; the drive is named | `PlacesTest`, `test_converters_sources.py` |
| A source that is read-only, or a file that may not be read or goes away | Makes no difference; nothing is ever written there | `PlacesTest`, `DamagedTest` |

Level files of the Xbox 360, with `test_converters_console_files.py` where no test file is named:

| What differs or goes wrong | What the tool does | Test |
|---|---|---|
| A level of a game or a console it doesn't open | Left out; the log says which of its kind can be opened | `test_converters_fast_files.py` |
| The files with the larger sizes are there | The largest is used: `highmip/<name>.hi`, or the last part in `imagefile<number>.pak` | `ConsoleGameTest` |
| The `.hi` file is missing or cut short | The size in the level is used; the log says that a smaller one had to do | `ConsoleGameTest` |
| `imagefile<number>.pak` is missing | A smaller size in the level is used if it has one, else the log names the file and says to pick the whole disc | `ConsoleGameTest` |
| A picture whose name was written earlier in the file | Not known by name, but its pixels are counted, so the others' are found | `PicturesInZoneTest` |
| The late pixels don't add up to the block they are in | None of them is guessed; those pictures are left out | `PicturesInZoneTest` |
| The same camo or arms in every level | Taken once | `ConsoleGameTest` |
| A game that has no camos (World at War) | Its levels aren't opened for them | `ConsoleGameTest` |
| A disc image instead of a folder | The same finds | `ConsoleGameTest` |
| Damaged levels, `.hi` and `.pak` files | Reads what is left or leaves that one out | `ConsoleZoneTest`, `DamagedFilesTest` |

Games that only a ripper opens (`rippers/`), with `test_converters_rippers.py` where no test file is named:

| What differs or goes wrong | What the tool does | Test |
|---|---|---|
| The ripper isn't there, or Wine isn't | Says so and how to go on by hand; the game is tried again the next time | `test_converters_locked_games.py`, `test_setup_tool_rippers.py` |
| It opens nothing at all, or writes nothing it was asked for | The game is not marked as done; it is tried again the next time | `test_converters_locked_games.py` |
| Its download unpacks to far more, or far more files, than any ripper | Not unpacked, nothing is left behind | `UnpackedRipperTest` |
| Keys or passwords of other programs are in the computer's environment | The ripper isn't given them | `RipperProgramTest` |
| The player says no to the download, or it fails | Asked once; the rest of the import goes on | `test_setup_tool_rippers.py` |
| The player has a version of their own in `input/rippers` | That one is used, unpacked or as it was downloaded | `test_setup_tool_rippers.py` |
| An antivirus program takes the ripper away | Says which folder to allow; it is unpacked again the next time | `test_setup_tool_rippers.py` |
| Another version of it than the tested one | Used: what counts is what it writes. Each version gets a folder of its own | `UnpackedRipperTest` |
| Its archive is damaged, is a web page, or has names that lead out of it | Not unpacked, nothing is left behind | `UnpackedRipperTest` |
| Its archive forgets to say that the program is one (OpenAssetTools 0.34.1 for Linux) | Made one that can be started | `UnpackedRipperTest` |
| It hangs | Ended when it neither says nor writes anything for ten minutes | `StartedProgramTest` |
| The computer sleeps meanwhile | The ripper gets its time all the same: only time in which it could work counts | `StartedProgramTest` |
| It can't open one level, or one picture | The others are still written | `test_converters_locked_games.py` |
| It stops halfway through a level | What it finished is kept but for the last file; the rest is asked of one more level that has it | `OpenAssetToolsTest`, `NamesInLevelsTest` |
| It can only write all models or pictures of a level (Black Ops II: 11 GB of models) | Only the arms, their materials and pictures, and the camos are kept; the rest is removed level by level | `OpenAssetToolsTest` |
| The same thing is in many levels | As few levels as possible are opened | `NamesInLevelsTest` |
| Arms, their material and their pictures are in different levels | Each is looked for in all levels | `LockedGameArmsTest` |
| A material's file is damaged | The arms wear what their own file names: the colour picture | `LockedGameArmsTest` |
| It fills the disk; the player cancels | Ended at once; what it wrote is removed | `StartedProgramTest`, `RippedGameTest` |
| It leaves out a picture without a word, because it opens other picture packs for each level, and never those of the game's updates (Black Ops II: the winter sleeves and the camos of its later packs) | The pictures are taken straight from the packs, an update's pack first; the ripper is asked only for those that no pack has, and then of one more level that has them | `test_converters_picture_packs.py`, `OpenAssetToolsTest` |
| A picture pack is damaged, cut short, of a console or of another version | Passed over; another pack or the ripper may have the picture | `PicturePackTest`, `PicturePacksTest` |
| Two packs have a picture of the same name | The pack of an update wins | `PicturePacksTest` |
| The game has its own list of its guns' camos (Black Ops II) | The list decides, whatever a picture is called. A camo's plain colour, for the parts of a gun without the pattern, is left out; other pictures with "camo" in their names are doubted. Not covered yet: camos that the game draws by swapping a gun's materials (gold, diamond) are among the doubted ones | `test_converters_camo_lists.py` |
| That list is damaged, or holds other things than it should | What can be read counts; without a list the names decide as in any other game | `CamoListTest`, `CamosOfAListTest` |
| A name that can't be a file's on this computer | Costs only that thing, with the reason | `OpenAssetToolsTest` |
| It writes a file about a model beside it ("xmodel/hands.json") | Not taken for a model of the first games, which have folders of the same name | `GloveConverterTest` |
| The game's own level files, which the ripper has opened | Nothing is said of them | `LockedGameTest` |
| A mod with a picture's name that would lead out of the ripper's folder | Never written | `test_converters_picture_packs.py` |
| The game is updated, and a camo now lies in another level | The same camo as before, no second one | `test_converters_locked_games.py` |

`COD3_DAMAGE_ROUNDS=25` before the test's command damages 25 times as many files. The damage is random, but the same each
time, so a fault can be looked at again. A new reader's good file goes into `tests/edge_case_files.py`, and is damaged
with the others from then on.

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
python -m unittest discover -s tests -p "test_*seven_zip.py"         7-Zip, and which one is used
python -m unittest discover -s tests -p "test_setup_tool_rippers.py" how a ripper is fetched, without fetching any
cmake -S recomp/src/game/camo/tests   -B build/camo-tests   && cmake --build build/camo-tests   && build/camo-tests/camo_tests
cmake -S recomp/src/game/gloves/tests -B build/gloves-tests && cmake --build build/gloves-tests && build/gloves-tests/gloves_tests
```

`-DGLOVES_TESTS_CHECKED=ON` adds the compiler's memory checks and `-DGLOVES_TESTS_THREAD_CHECKED=ON` its thread checks;
the camo tests have the same two with `CAMO`.

`ngl_vk/tests/camo_paint` draws painted squares without a window and compares their colours with the sums above.

## Sources

| Source | What it was used for |
|---|---|
| [io_model_semodel](https://github.com/dtzxporter/io_model_semodel) by dtzxporter | the description of `.semodel` |
| [cast](https://github.com/dtzxporter/cast) by dtzxporter | the description of `.cast` |
| [OpenAssetTools](https://github.com/Laupetin/OpenAssetTools) | the names of the parts of World at War's and Black Ops' structures, and what the lists of camos say that it writes for Black Ops II, and how a picture pack (`.ipak`) is laid out; it is run as a program, none of it is in the tool |
| [michaeloliverx's fork of OpenAssetTools](https://github.com/michaeloliverx/OpenAssetTools) (branch `xenon`, 8b73755, and the `iw3-xenon` branches) | how the level files of the Xbox 360's Call of Duty 4, World at War and Modern Warfare 2 are laid out: sizes and places only, none of its code |
| [codxe](https://github.com/michaeloliverx/codxe) by michaeloliverx | where those games keep the larger sizes of their pictures |
| [Greyhound](https://github.com/Scobalula/Greyhound) | the program names of games we don't have, and what it exports |
| The Linux kernel's `Documentation/staging/lzo.rst` | how a block packed with LZO1X is built (`lzo_block.py`), checked against the LZO library itself: 6,000 packed blocks came out the same |
| GIF89a specification (CompuServe, 1990) | `.gif` |
| Direct3D 11 documentation (Microsoft) | the block formats BC1 to BC7 |
| Call of Duty: World at War mod tools | what `.xmodel_export` looks like |
| [KisakBlack](https://github.com/SwagSoftware/KisakBlack), `cg_weapon_options.cpp` | which of a gun's pictures a camo replaces in Black Ops |
| [KisakBlack](https://github.com/SwagSoftware/KisakBlack) (commit c209116) and KisakCOD (the owner's copy of 2026-11) | a check of `tables/fast_files.json`: the sizes and places of Black Ops' and Call of Duty 4's structures are the same there (2026-12-22) |
| Call of Duty: Black Ops, its fast files and pictures | the sums of its guns' shader, and what each map of a camo holds |
| [BO1-Animated_Camos](https://github.com/5and5/BO1-Animated_Camos) by 5and5, who credits shippuden1592 | how the moving set of the camo packs works, and its speeds |
| [7-Zip](https://www.7-zip.org) by Igor Pavlov | opens `.rar` and `.7z`; it is run as a program, none of it is in the tool |
