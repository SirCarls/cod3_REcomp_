# Camos and gloves from your other Call of Duty games

The setup tool can take gun camos and first-person arms (with their gloves and sleeves) out of other Call of Duty
games and make them usable in Call of Duty 3. Everything is made on your PC from files you own: the project ships no
camos and no gloves, and your own files are only read, never changed.

Only you see what you add. Nothing is sent to other players, and nothing in the game's rules changes.

| Read on for | |
|---|---|
| [How to use it](#how-to-use-it) | the five steps |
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
2. Open the page **Camos & gloves** and fill the pool: drag files and folders from your file manager onto the page, or
   press **Add a folder...** or **Add files...**. As many as you like, of any kind:

   | You have | Put in |
   |---|---|
   | a whole game | its folder. The folder that holds several games (Steam's `common`) works too. A folder inside the game does too. |
   | a mod (a Black Ops III Workshop mod as well) | its folder |
   | a disc of the Xbox or Xbox 360 (`.iso`), a map pack, an add-on or a title update | the file. It needs no unpacking, may lie in a `.zip`, `.rar` or `.7z`, and may be in several parts (add the first, or all). |
   | a camo pack as you downloaded it (`.zip`, `.rar`, `.7z`), or unpacked | the file, or the folder. A file needs no unpacking. |
   | models you exported from a game | the folder you exported them to, with their pictures in it |
   | a file that **Add files...** doesn't show | choose **Every file** in that window, or drag the file onto the page |
   | single pictures or models | the files. Each picture becomes a camo, each pair of arms gloves, whatever it is called. |
   | a shortcut or link to any of these | the shortcut. What it points to is put in. |

   The first time, **Turn on dropping** asks to download a small part (under 1 MB). Without it, and where it doesn't
   work, the page says so in one line, and the two **Add** buttons do the same job.

3. Each place is looked into at once, and nothing is converted yet. Its row shows what it would give, with small
   pictures, names and counts, what the game has already, what may be something else and what can't be read. A large game
   takes one to three minutes; its row appears as soon as it is read, and you can keep adding meanwhile. Under the pool it says
   how much room on the drive the conversion needs.

   **Take out** (or the Delete key) removes what you chose from the pool. **Look inside** reads the places again, after
   you pressed **Cancel** for one. The look writes only into the folder `camo_look` in the game's output folder, never
   into the game's data.

4. Press **Put the camos and gloves in the game**. The gloves are made first and the camos after. A place that is broken
   or not there doesn't stop the others.

   **Not sure about these** appears when something was found that may be no camo or no gloves, a uniform for one. It is
   not in the game. **Show them** opens the list with a small picture of each; choose the ones you want and press **Add**,
   or **Not wanted** to take them off the list. **Search** shows only those with the words you type. You can leave it
   closed.

   The pool is kept. The next time, put in what is new and press the button again; places that haven't changed are
   skipped. **Cancel** stops it, what was made until then is kept, and the next press goes on.
5. In the game, press F2 and open **GAME > Camos**. Choose a camo and a pair of arms for all guns, or for one gun. If
   the game was running while you added something, press **Look again** there first.

To take something out of the game again, choose it in the page's list of camos or gloves and press **Remove**. Your own
files stay. It stays out until the place it is from changes, or until you take that place out of the pool and add it again.

The very same camo from two places is there once. Packs copy camos from each other and from the games. The same place
put in twice is in the pool once. Two different packs with the same name are both kept, and the second gets its folder
added to its name: "camos (Backups)".

**Which pictures become camos.** A folder or archive with nothing but pictures in it (a camo pack) gives all of them. A
game, a mod or any folder that holds programs or other files gives only the pictures named as camos, so a game's logos
and menu pictures stay out.

**Other drives.** A game on any drive can be put in. When a folder holds a second drive inside it (a mount or a linked
drive), that part is left out and the page says "another drive"; put that folder in by itself.

## Which game gives what

| Game | Camos | Arms and gloves |
|---|---|---|
| Call of Duty, United Offensive, Call of Duty 2 | it has none | read from the game |
| World at War | it has none | read from the game |
| Call of Duty 4, Modern Warfare 2, Black Ops, Modern Warfare 3 | read from the game | read from the game |
| Black Ops II | through its ripper | through its ripper |
| Black Ops III (the game itself) | export first | export first |
| A Black Ops III mod (its Steam Workshop folder) | read from the mod | export first |
| Any other Call of Duty | not supported: export first | not supported: export first |

| On the Xbox 360 (disc, installed game or unpacked folder) | Camos | Arms and gloves |
|---|---|---|
| Call of Duty 4 | read from the disc | read from the disc |
| Modern Warfare 2 | some are read; the PC version has all | some are read; the PC version has all |
| World at War | it has none | read from the disc |
| Call of Duty 2 | it has none | use the PC version |
| Black Ops, Modern Warfare 3 and everything newer | use the PC version | use the PC version |

**Read from the game** means: pick the game's folder and you are done.

**Through its ripper** means: the game keeps these files locked, and this tool has no keys to them. Other people have made
programs, called rippers, that open the copy you own. The tool starts the right one for you and takes the camos and arms
out of what it writes. See [Games with a ripper](#games-with-a-ripper).

**Use the PC version** means: on the Xbox 360 these files are locked or packed in a way nothing here opens. The same camos
and arms are in the PC version of the game.

**Export first** means: the game keeps these files packed or locked in a way this tool doesn't open, and no ripper it can
start does it well enough. An exporter reads them out of the game for you. [Greyhound](https://github.com/Scobalula/Greyhound) is one; its
page says which games it reads and what the newest ones need besides. Save the camo pictures, or the first-person arms
with their pictures, and then pick the folder they were saved in.

Another edition or a later patch of a game is read as well when its files are still built the same way. The log says when
the tool met a number it didn't know, and what it did.

You can also pick a folder that holds several games: the tool tells you for each one what to expect.

### Games with a ripper

Black Ops II is the one game here that needs one. You add its folder like any other. The first time, the tool asks
whether it may download [OpenAssetTools](https://github.com/Laupetin/OpenAssetTools), from the page of the people who make
it, not from us. It was tried with the real game.

- **It takes a while and needs room.** A whole game can take an hour and tens of gigabytes. What the ripper writes goes
  into the folder of your Call of Duty 3, and is removed again when the camos and arms are made.
- **The game isn't started**, and nothing in its folder is changed. The ripper only reads the game's files.
- **A newer or older ripper** of your own works too. Put its `.zip`, or the unpacked folder, into `input/rippers` in the
  setup tool's folder. The tool takes that one first and downloads nothing. This is also the way when the download's
  address has moved.
- **Your antivirus program** may stop a ripper, because few people have downloaded it. The log then says which folder to
  allow.
- **You said no**, or it didn't work? The rest of your list is done all the same. The game is tried again the next time you
  press the button, or you export its files by hand.

## Camos

Any picture can be a camo, your own too: add it with **Add files...**.

### Pictures

The tool reads `.iwi`, `.dds`, `.tga`, `.gif`, `.png`, `.bmp` and Valve's `.vtf` and `.vtex_c`, on their own or inside
`.iwd`, `.pk3`, `.zip`, `.rar`, `.7z`, `.vpk` and Black Ops III's `.xpak`. Archives inside archives are opened too, three
deep. It doesn't read `.jpg`, `.tif` or `.webp`: save those as `.png` first.

A game made with Valve's engine keeps a list file (`pak01_dir.vpk`) with numbered parts beside it (`pak01_000.vpk`). Pick
the game's folder or the list; a part picked on its own opens the list beside it. Titanfall 2 and Apex Legends use `.vpk`
files of their own kind, which this tool refuses and says so.

Counter-Strike's weapon finishes are not taken yet: the game can't draw them. The reader for them is in
`c3w/converters/sources/valve/` and switched off (`CamoConverter.TAKES_WEAPON_FINISHES`).

`.rar` and `.7z` files are opened with 7-Zip. If your computer has none, or one that can't unpack `.rar` files, the tool
asks you and then downloads the official one into its own `tools` folder.

The end of a picture's name says what it is for. Pictures in one folder whose names differ only there are one camo:

| The name ends in | It is |
|---|---|
| nothing special, or `_c`, `_col`, `_color`, `_colour`, `_d`, `_diff`, `_diffuse`, `_albedo` | the camo's colours |
| `_s`, `_spc`, `_spec`, `_specular` | how it shines, and in which colour; its alpha says how blurred the mirrored light is |
| `_env` | the tint of the shine; its alpha says how strongly the colours show |
| `_scroll` | the glow behind the colours: it shows where the colour picture's alpha is dark |
| `_n`, `_g`, `_o`, `_ao`, `_e`, `_m` and their long forms | not used on guns (bumps, gloss, shadow, other glows, masks) |

A camo with a shine picture covers the gun wholly, as gold does in Black Ops. A camo without one is paint: the gun's own
scratches, seams and shine stay visible under it. A shine picture alone is a camo too, black under its shine.

Which pictures are taken:

- **Pictures you added themselves:** all of them, whatever they are called.
- **A pack:** many replace a game's camos and much else (walls, trees, icons). If some pictures are named as the games name
  their camos (`camo_tiger_c`), only camos are taken. If none is, every picture becomes a camo.
- **A game, a mod, or a folder with models in it:** only the pictures that are named as gun camos (`camo_tiger`,
  `weapon_camo_gold`). Uniforms, vehicles and menus with "camo" somewhere in their names go to **Not sure about these**.
  Black Ops II has a list of its guns' camos; there that list decides, not the names.
- Pictures that arms wear (`viewarm_...`) are never camos; they are new gloves.

Many packs call every camo `camo_packapunch`. Then the folder a camo is in gives it its name.

### Moving camos

| You have | What to do |
|---|---|
| an animated `.gif` | Nothing. It moves as the .gif does. |
| a sheet with all frames in one picture | Say the grid in its name: `fire_4x3_c.png` has 4 frames across and 3 down. |
| a pattern that should slide over the gun | End its name in `_scroll`, with no other picture of that name beside it. |
| a glow that should slide behind the camo (Black Ops' moving Pack-a-Punch camos) | Name the camo `fire_c` and the glow `fire_scroll`. The glow shows where the camo's alpha is dark. |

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
glow_crawl_1 = 0.02 0.12
glow_crawl_2 = 0.24 0.06
```

| Setting | What it says |
|---|---|
| `name` | The name in the lists. |
| `crawl` | How far the pattern slides in a second, in pattern widths: to the right, then downwards. |
| `frames` | A sheet's frames: across x down. |
| `frame_count` | How many frames the sheet has, when its last row isn't full. |
| `frames_per_second` | How fast the frames change. |
| `scale` | How often the pattern repeats across the gun. |
| `glow_crawl_1`, `glow_crawl_2` | A glow is laid over itself, and each of the two copies slides at its own speed. Written as `crawl`. |

Without it a sliding camo moves 0.02 pattern widths to the right and 0.12 downwards in a second, a glow has the two
speeds shown above, and a sheet shows 15 frames a second. All of it follows real time, so a camo moves the same at 5
frames a second and at 500.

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

- **From a camo pack:** many packs for Black Ops have skins, which are new pictures for the arms of its players
  (`viewarm_usa_pow_left_c`, `viewarm_rus_prisoner_c`, `viewarm_usa_hazmat_c`, `viewarm_vtn_nva_camo_c`). They need Black
  Ops itself in the list too, before or after the pack. Each skin becomes a pair of arms of its own, named after its folder in the pack, and the
  arms you had stay as they are. A picture the skin doesn't bring (its bumps or its shine) is the arms' own.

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

## Packs we tested

Made by others, and not part of this tool: you open the links and download them yourself. The page's own list of them is
`c3w/converters/tables/tested_packs.json`, so a new address or another pack is one entry there.

**[BO1 custom camo mega pack, 1000 camos for weapons, maps, skins and more](https://forum.plutonium.pw/topic/21640/zm-bo1-custom-camo-mega-pack-1000-camos-for-weapons-maps-skins-more)**, by its author on the Plutonium forum

- Download: [its folder on Google Drive](https://drive.google.com/drive/folders/1RQs3K-U3BJEers0xq8x3TxwkO794sAC0). It may move; if it doesn't open, see the pack's page.
- 698 of its 700 camos became camos here, 10 of them moving, and 262 glove skins were made for the arms of Black Ops. 14
  camos and 7 glove skins were looked at in the game, on Linux and with the Windows program under Wine. The other 2 have
  a colour picture that can't be read. A camo that is in the pack twice is now taken once, so your number may be lower.
- For the glove skins add Black Ops to the list too.
- Tested 2026-12-22 with this copy: `Camo Megapack.rar`, 12,560,341,874 bytes, SHA-256
  `88ab25ddfd8e1752419e9f7d61df7074544ebccf22e7e7c16f32a30678d728b6`. A newer pack will differ. That is no problem: a pack is read by what it holds, not by its name or
  its sum.

**[My almost complete BO2 pack, usable camos for all guns (MP)](https://forum.plutonium.pw/topic/32218/my-almost-complete-bo2-pack-new-update-usable-camos-for-all-guns-mp/2)**, by its author on the Plutonium forum

- Download: [its file on MEGA](https://mega.nz/file/bjwx3BbA#K-CYms-8ChxmHy8hqQi74Ysw4A9X_VLNxV-mDBO5dYc). It may move; if it doesn't open, see the pack's page.
- 61 camos were made of it. 5 more are in it twice and were taken once, and 48 pictures for the menus were left out. The
  camos have not been looked at in the game yet.
- Tested 2026-12-22 with this copy: `my Custom BO2 Pack.iwd`, 114,104,528 bytes, SHA-256
  `710056198c8e7f45c9a50804e8660c11b3fd75ecc0ce6793b2ab8f2b9cd0af95`. A newer pack will differ, and that is no problem here either.

## When something is missing

The setup tool's **Log** page has a line for every file that was left out, and the game's log one for every file it
refuses. The usual reasons:

| It says | What it means |
|---|---|
| "nothing found that can be used" | No picture there is named as a camo and no model as arms. Add the pictures or models themselves. |
| "not there now" | The folder was moved, or its drive isn't connected. |
| "Already in the pool: ..." | You put in something that is there already. |
| "Left out, because nothing is there ..." | A shortcut or link that leads nowhere. |
| "damaged, or not a picture this tool reads" | A broken file, or one of another kind than its name says. |
| "no archive or disc image, whatever its name says" | A broken download, or a web page saved in place of the file. Get it again. |
| "Dropping files is off: ..." | The part for dropping doesn't load on this computer. The **Add** buttons do the same. |
| "the game has already" | The very same camo came from another place. |
| "packed for the console in a way this tool doesn't open" | This Xbox 360 game's files are locked or packed. Add the PC version of the game instead. |
| "a smaller size of it is used" | The file with the picture's full size is missing. Add the whole disc, not single files of it. |
| "still being downloaded, or the download broke off" | The download is still running, or broke off. Press the button again when it is done. |
| "is an archive in several parts, and ... is missing" | Put all parts into one folder. |
| "packed in a way this tool doesn't open" | Export the files first: [Which game gives what](#which-game-gives-what). |
| "no colour or specular map could be read" | None of the camo's pictures that say its colours or its shine is of a kind the tool reads. |
| "no colour map: black under its shine" | The camo was made from its shine alone, as it looks in Black Ops. |
| "a black colour map and no other" | The camo was made, and makes the gun black. Its colours were in a picture you don't have. |
| "not used: ..." | The camo was made; its bump, gloss or mask pictures have no use on a gun. |
| "needs 7-Zip to be opened" | Let the setup tool download 7-Zip when it asks. On a Mac, install it yourself. |
| "a number this tool doesn't know" | The file is of an edition nobody has tried. It was read the way that fits; look at what came out. |
| "of another game or another console" | No known way of reading fits the file. Export its models, or use the PC version. |
| "is locked with a password" | Unpack the archive yourself and pick the folder. |
| "another drive" | An import stays on the drive of the folder you picked. Pick the folder on the other drive too. |
| "drawn in one plain colour" | The arms' colour picture wasn't found, or is of a kind the tool doesn't read. |
| "skins left out: the arms they are made for aren't in the game yet" | Add the game the pack is made for to the list, and press the button again. |
| "looks the same as" | The game has these arms under another name too, and they were made already. |
| "the drive is full" | What was made until then is kept and works. Make room and press the button again. |
| "The output folder can't be written to" | The game's folder is locked, or its drive is. Unlock it, or pick another folder. |
| "a fault in this tool, please report it" | That one camo or model was left out, the others are made. Please send us the log. |

In the game's log, `cod3: camo: ... loaded: 4096 x 4096 ...` means that the camo is on the graphics card at that size, and
`cod3: gloves: player 1: springfield wears ...` that a choice is on the screen.

## Without a window

Run these in the `COD_3_WAW_Setup-tool` folder. `GAME` is the output folder you built the game into:

```
python -m c3w.converters all    import  FOLDER_OR_FILE...  GAME
python -m c3w.converters camos  import  FOLDER_OR_FILE...  GAME  [--pack | --every-picture]
python -m c3w.converters gloves import  FOLDER_OR_FILE...  GAME  [--every-model]
python -m c3w.converters camos  list    GAME
python -m c3w.converters gloves remove  GAME  ID...
python -m c3w.converters models list    FOLDER_OR_FILE...
```

`all import` is what the page's button does. The others are for one kind and leave more to you: `--pack` takes every picture
when no name says which are camos (files that you name yourself are taken so without it), `--every-picture` takes every
picture whatever its name, and `--every-model` opens every model.
`models list` shows which models a folder holds without making anything. Here 7-Zip has to be installed for `.rar` and
`.7z` files.

## Limits

- A picture's side: 8192 pixels. A moving camo: 128 frames; a longer or larger `.gif` keeps evenly spread ones.
- One pair of arms: 16 parts with 65,535 corners each.
- One import: 65,536 camos.
- A camo covers most of a gun, not every part: the wooden front of the Springfield, for one, keeps its own look.
- Guns, props and characters can't be converted yet. The tool already reads their models (`models list`); turning them
  into something the game can use is not made yet.
