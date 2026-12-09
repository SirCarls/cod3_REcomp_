# Finest Hour: the Direct3D stand-ins, and which are native

[fh-native] 2026-12-01. Source of truth: the game's own XBE (`default.xbe`, its D3D section 0x0021E000-0x0022F000
and the callers in .text), read with a plain x86 disassembler. The XDK's D3D8 is statically linked; each function
below is a stand-in row in `fh/config/stand_in_functions.tsv`, and the port answers it in C.

No third-party code was used or copied. Every answer comes from the XDK code at the address itself.

## How the census was made

1. Every `direct3d` row whose answer was `zero` (the stand-in did nothing and returned 0): 201 rows.
2. For each, the call sites outside the D3D section (the game's and RenderWare's own calls). Rows with no outside
   caller are only reached from other D3D functions that are themselves stand-ins, so they never run.
3. For each called row, its code at the address, to see what the XDK does: what it writes, what it returns.

## Made native (fh/src/fh_d3d_native.c)

| Address | Function | Was | Now |
|---|---|---|---|
| 0x00222360 | SetRenderState_Simple (ecx method, edx value) | dropped | method looked up in the game's table 0x002DB628, handed to SetRenderState |
| 0x002227A0 | SetRenderState 146 + CULLMODE 147 | dropped | both set |
| 0x00222BD0 / 0x00222D50 / 0x00222D90 | SetTextureStageState 28 / 29 / 30 | dropped | set |
| 0x00222CE0 | SetTextureStageState (types 0-27) | dropped | set |
| 0x00220A60 / 0x0021F370 | Set / GetScreenSpaceOffset | getter left the floats unwritten | kept and handed back |
| 0x0021EF80 | GetCreationParameters | unwritten | adapter 0, HAL, HARDWARE_VERTEXPROCESSING, PUREDEVICE from the device flags |
| 0x0021F170 | GetViewport | unwritten | the viewport SetViewport kept |
| 0x0021F260 | GetScissors | unwritten | the device's own scissor words |
| 0x002201F0 | GetTexture | returned 0 | the stage's texture |
| 0x00221430 | GetVertexShader | unwritten | the handle SetVertexShader kept |
| 0x002216D0 | GetVertexShaderConstant | unwritten | the constant registers (c-96..c95) |
| 0x00220490 | GetDisplayFieldStatus | unwritten | progressive, 60 Hz vblank count from the PC clock |
| 0x00223C40 | D3DResource_GetType | returned 0 | the type from Common/Format, as the XDK decides it |
| 0x00223FA0 / 0x00224020 | Texture_GetSurfaceLevel / CubeTexture_GetCubeMapSurface | returned 0 | the level's (and face's) surface, as the XDK makes it; one kept block per texture, face and level |
| 0x0021F490 | GetDisplayMode | unwritten | the back buffer's size and format, 60 Hz, progressive |

Why the getters matter: RenderWare keeps a D3D state block (capture 0x0018352E, apply 0x001836C1, both through
0x0017CA99, vtable 0x002F27C8). The capture reads all of those getters and the apply sets each value back, so with
getters that did nothing an apply set the viewport, the vertex shader and the textures from stale memory.

## The push buffer the game writes itself (2026-12-01)

RenderWare writes three things straight into the push buffer through BeginPush/EndPush: Im2D's RenderPrimitive
(0x001D7990, from its call at 0x001D7C48) when its vertices are under 0x2000 bytes, and two screen quads (0x001CF4EC,
0x001D5CEF). The stand-ins returned 0, so those words went to guest address 0 and the small Im2D draws were never drawn
(99-332 BeginPush calls a run in runs/lin1). Now the push room comes from the port's push area (fh_push.c) and EndPush
draws Im2D's begin / inline array / end as `fh_d3d_draw_vertices_up(primitive, words x 4 / stride, words, stride)`,
the stride from the vertex format set just before: the same draw RenderWare makes itself at 0x2000 bytes and over
(0x001D7D0C). The screen quads are drawn only with `FH_PUSH_DRAW=all` until a run proves them; `FH_PUSH_DRAW=0`
draws none. Register adds the loader's base to the resource's data as the code at 0x00223CD0 does.

## Still to do, in order of effect

1. **Render to texture.** The surfaces are now real (above); SetRenderTarget (fh_d3d_state.c) still draws every
   target into the picture. The FH renderer thread makes fh_draw honor the target (a host texture per surface,
   copied back into the texture's memory when the game reads it).
2. SetScissors (0x002205B0): writes the NV2A's clip words straight into the push buffer. Its only caller is the
   state block's apply (0x00183750), which sets back what GetScissors read (no scissors), so it has no effect yet.
3. Done 2026-12-01 (above): BeginPush/EndPush (0x00224E00/0x00224E20), the push room 0x002252D0 and resource
   Register (0x00223CD0). 0x00224DE0 (is a push point still ahead of the GPU) stays 0: the port's GPU work is done
   when the draw returns.
4. Rows with no caller outside the D3D section: no effect, left as they are.
