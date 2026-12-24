# Finest Hour: DirectSound stand-ins that do nothing ("zero" rows), who calls them, and what that means

[fh-native] 2026-12-14. Static only (no runs). Source of truth: the Europe v3 default.xbe
(md5 af0a66b99b0140e42341246f3e75a88e) and the project's own names (acct2-fh/v3/names/names.tsv).
Scripts and outputs: `W/results/fh-native/dscensus/` (census.py/txt, chain.txt, s30-s35).
Companion of `fh/docs/D3D-CENSUS.md`.

## Result

No "zero" DirectSound row needs a native body for single-player play. The game's own sound goes through
RenderWare Audio's driver, whose 45 calls `fh_sound.c` already answers natively. Every other caller of a zero row
belongs to a part of the game the port does not run (the DSP effects image, Xbox Live voice) or is a compiler thunk
that only DirectSound's own objects use. One level question is left open (section 3).

## 1. Census

`stand_in_functions.tsv` has 425 DirectSound rows whose stand-in returns 0 and does nothing. A scan of every
non-DSOUND section for calls, jumps and 32-bit references to them finds 68 rows referenced from outside DSOUND,
mostly from DirectSound's vtables in `.rdata`. The rows with direct `.text` callers, by caller:

- 0x1641DB-0x164A11, RW Audio init, which loads `d:\data\dsstdfx.bin` (the DSP effects image) and sets it up.
  Rows: SetEffectData, DirectSoundUseFullHRTF, DoWork, Release, 0x234859, 0x234875, 0x23489C, 0x2348ED,
  0x234905, 0x234941. Decision: not run, on purpose. The port mixes on the PC (`fh_sound_mix.c`) and does not run
  the DSP image. UseFullHRTF only picks HRTF quality; `fh_sound.c` pans 3D voices itself.
- 0x184AEC-0x188B00, `XVOICE::CXHVEngine_*`, `CVoiceMailMode_*` and `CVoiceChatMode_*` (names.tsv): Xbox Live
  voice chat and voice mail. Rows: CreateStream, the Stream SetMixBins / SetMixBinVolumes / SetHeadroom / FlushEx,
  SetEffectData, SetMixBinHeadroom, DoWork, Release. Decision: not needed. It needs an Xbox Communicator through
  XPP (calls to 0x2D437F and 0x2D973F) and Live. Its callers are UIX (the Live UI, 0x17A000-0x184A00) and game
  code at 0x129xxx and 0x12Axxx-0x12Cxxx.
- 0x14F9D5 and 0x14F9DD: `sub ecx,4 / sub ecx,8; jmp` this-adjustor thunks into 0x23514E and 0x238017.
  DirectSound's own COM interfaces, reached only through its vtables.
- 32-bit values at 0x194253 and 0x1EB1C7 equal to 0x238366 (CMcpxNotifier_GetStatus): constants inside XVOICE
  codec code and the CRT (`__flswbuf`). Not calls.
- 0x6AB4D, on the main path (0x12CC50 -> 0xA4940 -> 0xA4720 -> 0xA47A0 -> 0x6AAE0): game sound init, right after
  RW Audio is opened. Row: IDirectSound_SetMixBinHeadroom. See section 3.

## 2. D3D items left in D3D-CENSUS.md

- SetScissors (0x002205B0): its only caller is 0x00183750, inside `UIX::CDeviceState_RestoreState` (0x001836C1,
  names.tsv), the Live UI. It sets back what GetScissors read (no scissors). Nothing to do.
- Render to texture: owned by the FH renderer thread.

## 3. Open: the game's mix-bin headroom for crosstalk bins (level, not a crash)

0x6AAE0 loads `dsstdfx.bin`, opens RW Audio (0x164090), then loops `esi = 6; esi < 9` calling
`IDirectSound_SetMixBinHeadroom(ds, esi, 0)` (0x6AB47-0x6AB5B). So mix bins 6, 7 and 8 (XTLK FL, FR, BL) get
headroom 0. Bin 9 (XTLK BR) is not in the loop and keeps the default.

The XDK's defaults (CDirectSoundSettings_ctor 0x00235A85): bytes +0x10..+0x2E (bins 0-30) are 1 (`rep stosd` of
0x01010101), byte +0x2F (bin 31) is 0. CMcpxAPU_SetMixBinHeadroom (0x00237D0F) writes `value & 7` to the APU at
0xFE820200 + bin * 4, so each step is one of eight hardware levels (6 dB a step in the XDK's units).

What is not settled from the binary alone: whether one mix-bin headroom step is a 6 dB cut or a 6 dB gain at the
APU's output, and so whether the three XTLK bins sound 6 dB louder or quieter than the speaker bins on an Xbox.
`fh_sound.c` maps XTLK bins straight to speakers (FL, FR, BL, BR at line 342) and models only per-voice headroom.
Because the direction is unknown, nothing is changed. To settle it: a hardware capture, or a reference APU
implementation (for ideas only), then one constant in `fh_sound.c` for bins 6-8 against bin 9 and the rest.
