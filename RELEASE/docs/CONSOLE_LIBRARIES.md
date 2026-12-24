# The console makers' libraries inside the games

Microsoft's Direct3D, math, sound and system code is part of every Xbox 360 game's program. It is the console maker's own answer to "how is this meant to be used", so it comes before any oracle, build or game run ([the rule](ORACLES.md#the-rule-an-oracles-answer-before-landing)). Two causes were found this way in one day: why our first drawing hung the 360's graphics chip, and why the visibility tests behind light flares never worked.

Checked on 2026-12-22. About 3,100 functions are named in Call of Duty 3, 1,400 in its multiplayer program, and 40 to 210 in each later game.

## Find a function

From the project folder. It only reads files, and works in REA jobs:

```bash
python3 -I -B dev/tools/console_libraries/library_functions.py find cod3 mip level     # all words must match
python3 -I -B dev/tools/console_libraries/library_functions.py at cod3 0x822FA700      # what starts at this address
```

Then read the function itself:

- **as translated code:** search `sub_822FA700` in the game's generated code (the folder `generated` of a finished build);
- **as C:** the decompiled files, `dev/x360-family/GAME_360/sp/decomp.zip` and `dev/waw-decomp/*/decomp` (which game is where: `dev/x360-family/README.md`);
- **what it answers for your numbers:** [function replay](ORACLES.md#how-to-send-a-function-to-the-xbox-360-function-replay) runs it on the real 360, and `console_answers.py look` knows whether that has happened.

**You found another one?** Add a line to `dev/x360-family/libs/found_later.tsv` (game, address, name, library, confidence, purpose, source) and the next search shows it.

## The ones asked for most

An empty field means nobody has looked yet, not that the game lacks it. CoD3 is the campaign.

**Drawing**

| Function | Tells you | CoD3 | CoD3 MP | CoD2 | CoD4 | WaW | BO1 |
|---|---|---|---|---|---|---|---|
| `D3D_WriteAluConstants` | how shader constants go to the chip: groups of four | `822FA700` | `822C92F0` | `820B8C30` | `820A2198` | `82361700` |  |
| `D3D_WriteFetchConstants` | how texture and vertex settings go to the chip: six words each | `822FA5A0` | `822C9190` | `820B8B38` | `820A2038` | `823615A8` |  |
| `D3D_WriteShadowRegisters` | which registers are sent together | `822FA360` | `822C8F50` | `820B8A78` | `820A1DF8` | `82361368` |  |
| `D3D_FlushShaders` | how shaders are loaded | `822FB4B0` | `822CA0A0` | `820B9AC8` | `820A2F30` | `82362528` |  |
| `D3D_InitHardwareState` | the state the chip needs before the first drawing | `822FE810` | `822CD400` |  |  |  |  |
| `D3D_SetDefaultState` | the default of every render and sampler state | `822FDC58` | `822CC848` |  |  |  |  |
| `D3DDevice_DrawVertices` | what a draw sends, in order | `822F3620` | `822C2340` |  |  |  |  |
| `D3DDevice_DrawIndexedVertices` | the same with an index list | `822F3A28` | `822C2748` | `820A7228` | `8209BD80` | `82352F00` |  |
| `D3DDevice_Resolve` | how a picture is copied out of the chip's own memory | `822EFFF0` | `822BED10` |  |  |  |  |
| `D3DDevice_Clear` | how the picture and depth are cleared | `822F79E0` | `822C65D0` |  |  |  |  |
| `..._AlphaRef` | the alpha limit is value / 255 as a float | `822E71A0` | `822B5F68` |  | `82095750` | `823567B0` |  |
| `..._DepthBias` | depth offset, no scaling | `822E7830` | `822B65F8` |  |  |  |  |
| `..._MinFilter` | filter and anisotropy bits of a texture | `822E8520` | `822B72F0` |  |  |  |  |
| `D3DDevice_BlockUntilIdle` | how the game waits for the chip | `822F2C20` | `822C1940` |  |  |  |  |
| `D3D_ReportGpuHang` | what Microsoft reads out when the chip hangs | `822FD9B8` | `822CC5A8` |  |  |  |  |

**Visibility (light flares, particle limits)**

| Function | Tells you | CoD3 | CoD3 MP | CoD2 | CoD4 | WaW | BO1 |
|---|---|---|---|---|---|---|---|
| `D3DDevice_CreateQuery` | type 9 counts visible samples | `822ED158` | `822BBE78` |  |  |  |  |
| `D3DQuery_Issue` | begin and end of a test | `822ED390` | `822BC0B0` |  |  |  |  |
| `D3D_WriteZPassDone` | where the two reports land: begin at slot + 0x20, end at slot + 0 | `822EC630` | `822BB378` |  |  |  |  |

**Textures**

| Function | Tells you | CoD3 | CoD3 MP | CoD2 | CoD4 | WaW | BO1 |
|---|---|---|---|---|---|---|---|
| `D3DDevice_SetTexture` | which words of a texture the chip gets | `822EBE40` | `822BAB88` |  | `82099D38` |  |  |
| `D3D_GetMipLevelLayout` | where each smaller level lies | `822EAC48` | `822B9990` |  |  |  |  |
| `D3D_SetTextureHeader` | how a texture's six words are made | `822EB308` | `822BA050` |  |  |  |  |
| `D3D_GetMaxMipLevels` | how many levels a size has | `822EA0E8` | `822B8E30` |  |  |  |  |
| untile a picture | where each block of a tiled picture lies | `82362690` | `82332298` |  |  |  |  |
| byte swap of a texture | the three swap modes | `8235FAE0` | `8232F6E8` |  |  |  |  |
| DXT1 block to floats | Microsoft's own DXT1 colours | `82363710` | `82333318` |  |  |  |  |
| DXT3 block to floats | the same for DXT3 | `82363CA0` | `823338A8` |  |  |  |  |
| DXT5 block to floats | the same for DXT5 | `823647C8` | `823343D0` |  |  |  |  |
| `D3D_SrgbTransfer` | the sRGB curve | `822FCAC8` | `822CB6B8` |  | `8209F258` |  |  |
| `D3D_BuildHardwareGammaRamp` | brightness on its way to the TV | `822FCC28` | `822CB818` |  |  |  |  |

**Math and system**

| Function | Tells you | CoD3 | CoD3 MP | CoD2 | CoD4 | WaW | BO1 |
|---|---|---|---|---|---|---|---|
| `sin` | sine of a double | `8234B538` | `8231AA78` |  |  |  |  |
| `cos` | cosine of a double | `8234B610` |  |  |  |  |  |
| `atan2` | angle of a vector | `8234ED28` |  |  |  |  |  |
| `pow` | power | `8234DD18` | `8231B278` |  |  |  |  |
| `exp` | e to the power | `8234F180` |  |  |  |  |  |
| `log` | natural logarithm | `8234E980` |  |  |  |  |  |
| `fmod` | remainder | `8234C850` |  |  |  |  |  |
| `floor` | round down | `8234F0E0` |  |  |  |  |  |
| `tan` | tangent | `8234BBD8` |  |  |  |  |  |
| `acos` | arc cosine | `8234D0D8` |  |  |  |  |  |
| `sqrt` | root | `823512F0` |  |  |  |  |  |
| `qsort` | sort order of equal items | `8234B780` | `8231ACC0` |  |  |  |  |
| `rand` | the C library's random numbers | `8234C0A8` | `8231BDF8` | `82298B90` | `820ECD50` |  |  |
| `memcpy` | copy | `8234F460` | `8231E8C0` | `8229DD00` |  |  |  |
| `QueryPerformanceCounter` | reads the console's clock | `82345740` |  |  |  |  |  |
| `QueryPerformanceFrequency` | what the console says its clock runs at | `82345708` | `82313D50` | `822897B0` | `820E47E8` |  |  |
| `GetTickCount` | milliseconds since start | `82345B58` |  |  |  |  |  |
| `Sleep` | waits | `823438C0` |  |  |  |  |  |
| `CreateThread` | start of a thread | `82343918` |  |  |  |  |  |
| `XamInputGetState_wrapper` | reads a controller | `82344F98` |  |  |  |  |  |
| `WaitForSingleObject` | waits for a thread or an event | `82343880` |  |  |  |  |  |

## Which libraries each game has

| Game | Direct3D | Where to read on |
|---|---|---|
| Call of Duty 3 | 2.0.3424 | [COD3_LIBRARIES.md](COD3_LIBRARIES.md) (map of the whole program), [COD3_D3D.md](COD3_D3D.md), [COD3_AUDIO.md](COD3_AUDIO.md) |
| Call of Duty 2 | 2.0.2099 | [D3D-FAMILY.md](../dev/agents/waw-decomp/D3D-FAMILY.md), section 3 |
| Call of Duty 4 | 2.0.6132 | the same page, section 4 |
| World at War | 2.0.7645 | the same page, section 5 |
| Black Ops | not looked up | only functions with the same machine code as in Call of Duty 3 are named |
| Big Red One, Finest Hour | the Original Xbox's own Direct3D 8 | [xdk_stand_ins.py](../tools/bro_decomp/xdk_stand_ins.py) and `dev/agents/acct2-fh/pending-b68/stand_in_functions.tsv` name the functions our code stands in for |

## How far to trust it

- The names are ours, given after reading the code. `high` means the code leaves no doubt, `low` is a guess.
- In the other games, a name was carried over because the machine code is the same, instruction for instruction. Different versions of Direct3D keep things in different places: read the version of the game you work on.
- A library shows how Microsoft uses the console. What the hardware does with it, only the console proves.
- The name tables and decompiled code come from the owner's discs and stay private (`dev/`). Describe what a function does; don't copy its code.
