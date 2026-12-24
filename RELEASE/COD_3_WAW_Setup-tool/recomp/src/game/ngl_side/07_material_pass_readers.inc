// ngl_side/07_material_pass_readers.inc: part 7 of 33 of ngl_side.cpp, 1560 lines moved here unchanged (2026-12-21 split).
// Not compiled on its own: ngl_side.cpp includes every part in order, so all parts still form one
// translation unit and the program is the same. The namespaces below are the ones this code was in.

namespace cod3::ngl_side {
namespace {

FabricPass ReadFabricPass(const LookSource& look) {
  FabricPass out;
  const PassBinding binding = look.Binding();
  if (!binding.ok) return out;
  out.third_person = binding.rows_at == kRowsSoldierFabric;
  out.skin = binding.rows_at == kRowsSoldierSkin;  // rn32
  const SunRegisters* registers = nullptr;
  for (const SunRegisters& r : kSunRegisters) {
    if (r.rows == binding.rows_at) registers = &r;
  }
  if (!registers || !binding.values) return out;
  // [rexglue-native thread2 helper] 2026-11-25 byname: each register as the pass's own pixel shader names it (a
  // NoShadows twin packs them elsewhere), kSunRegisters' numbers when it doesn't (PassRegistersByName). The names, from
  // the shaders' saved tables (the work folder's runs/rexglue-native-lvl-al-mace2/shots: front1, draw33, draw24):
  // 3BA30872 __1_COD_SHADOW_PROJCOLOR_cmn c27; 21168F53 position_Light0 c28, __73_COD_SHADOW_PROJCOLOR_cmn c29,
  // __77_SHADOW_FARZ_cmn c30, __63_SHADOW_GREYLEVEL_cmn c31; 3949D29E the same names at c33-c36. (The irradiance rows
  // need no name: rows_at is where the pass binds the light block's +0xF0, whatever the shader.)
  const PassRegisterWant want[4] = {{"COD_SHADOW_PROJCOLOR", registers->color},
                                    {"position_Light0", registers->place},
                                    {"SHADOW_FARZ", registers->farz},
                                    {"SHADOW_GREYLEVEL", registers->grey}};
  uint32_t named[4];
  look.Registers("fabric", want, 4, named);
  out.sun_bound = look.SunColor(binding, named[0], out.sun_color);  // rn31
  out.sun_placed = look.SunPlace(binding, named[1], out.sun_place);
  float fade = 0.0f, floor = 0.0f;
  if ((out.third_person || out.skin) && look.ShadowNumber(binding, named[2], &fade) &&
      look.ShadowNumber(binding, named[3], &floor)) {
    out.shadow_fade = fade;
    out.shadow_floor = floor;
  }
  return out;
}

// [rexglue-native] 2026-11-09 rn34: the guns' metal pass (pixel shader CFC45995D1294CCE: the Springfield, the BREN;
// rn21/rn22). Its irradiance rows start at c19, as the soldiers' uniforms' do, but it also binds c32: its material, all
// from the state's value block, is texture_brightness c29.x, Reflection_Amt c30.x, SpecularPower c31.x and Metal_Hue
// c32.xyz (The Mace's Springfield: 1, 0.25, 35, (1.122 1.049 1.047)); COD_SHADOW_PROJCOLOR is its c28, and c17.x a bias
// the shader adds to the cube's direction (0 there). ok only when all four of the material's are bound and read.
constexpr uint32_t kRowsMetal = 19;
// [rexglue-native-guns] 2026-11-11 rn49c: the game has more than one metal shader with these rows (the falaise dump,
// acct2-bro-shaders): CFC45995D1294CCE (the BREN and Springfield material: c29-c32 from the value block, c33 not);
// 5CA91BD2CD3CBA09 (alpha-tested, no shadow map, its cube in tf1: c28 the normal map's scale, c29 Reflection, c30 the
// power, c31 the cube's blur, c32 the specular map's tint, c33 its light's color, all from the value block; its mask is
// the specular map x c32 alone, no rim, no scratch, no hue); and the view models' 565BDF8642BC64BC / D680A2FF7F96DC2E
// (CFC45995's math with the material's numbers compiled in: only c28 COD_SHADOW_PROJCOLOR and c29 texture_brightness
// from the value block). rn34 took any pass with c29-c32 bound as CFC45995 (5CA91BD2's power 56.28 became its
// reflection), and the compiled-in ones fell back to side88's sphere-mapped "shiny" draw.
// [acct2-bro] 2026-11-11 rn50a: kMetalFloor, the Thompson's 687855C9BA600FC3 (ReadMetalFloorPass below)
// [acct2-bro] 2026-11-12 rn51b: kMetalPlain, the M1 Garand's two (ReadMetalPlainPass below)
enum MetalKind : int { kMetalNone = 0, kMetalBound, kMetalAlphaTested, kMetalCompiledIn, kMetalFloor, kMetalPlain };
struct MetalPass {
  bool ok = false;
  float brightness = 1.0f, reflection = 0.0f, power = 1.0f;
  float hue[3] = {1.0f, 1.0f, 1.0f};
  float cube_bias = 0.0f;
  bool sun_bound = false;  // c28 read from the value block (else the light block's, as before)
  float sun_color[3] = {};
  // [rexglue-native-guns] 2026-11-11 rn49c: the kind, the rim (CFC45995's c254.y/z and c255; 5CA91BD2 has none: edge
  // 2, scale 1000 and a black color make its mask the specular map alone) and the cube's blur (the gradient length)
  MetalKind kind = kMetalNone;
  float rim_edge = 0.337f, rim_scale = 3.546f, rim[3] = {0.294f, 0.316f, 0.412f};
  float blur = 0.13f;
  float mask_floor = 0.0f;  // [acct2-bro] 2026-11-11 rn50a: kMetalFloor's grey under the rim (0: the base, as CFC45995)
  float normal_depth = 0.0f;  // [acct2-bro] 2026-11-12 rn51b: the shader's Normal_Map_Depth (0: the map as it is)
  bool mask_twice = false;  // [acct2-bro] 2026-11-22 rn112: the mask added twice (873FA02E: drawn as the scratch too)
};
// [rexglue-native-guns] 2026-11-11 rn49c: the compiled-in numbers of the view models' metal (565BDF86 / D680A2FF), as
// the game's GPU holds them at their draws (rn49a): Reflection_Amt, SpecularPower, Metal_Hue, the rim's edge, scale and
// color, the cube's blur
struct MetalCompiledIn {
  float reflection, power, hue[3], rim_edge, rim_scale, rim[3], blur;
};
constexpr MetalCompiledIn kMetalCompiledInNumbers = {0.25f, 35.0f, {1.122f, 1.04883f, 1.04683f}, 0.337f, 3.546f,
                                                     {0.294f, 0.316f, 0.412f}, 0.13f};
// [acct2-bro] 2026-11-11 rn50a: a pass's pixel shader's own numbers (defined by ProbePassShaders, whose way it is)
bool PassPixelLiterals(uint8_t* base, uint32_t node, uint32_t words[32]);
#if !defined(COD3_NGL_VK)  // [acct2-bro] 2026-11-21 a build without ngl_vk (the 11-21 Windows log): none read
bool PassPixelLiterals(uint8_t*, uint32_t, uint32_t[32]) { return false; }  // (ProbePassShaders is ngl_vk only)
#endif
// [acct2-bro] 2026-11-15 rn95a: the view model's hands' pass (the arms' pixel shader CDBAC6026B525050: its irradiance
// rows from c18, as the sleeves'; a Noise_Swatch and no fabric mask). Its own numbers (PassPixelLiterals: c248-c255)
// give the shader its shape, c252 (0 1 -0.5 2), c253.zw (0.5 -1), c254.w -1, c255.y 1 and c251.x 3 (the 3 of
// e^2 (3 - 2e), e = saturate(1 - N.V): mix(c254.x, 1, s) as the heads' skin takes it), and carry its look: c254.x the
// lift where the hand is seen edge-on, c254.xyz the tint on its color map, c253.x the noise swatch's share in the
// highlights' mask, c253.y their power from the sun (c255.w from the nearest point light: the same one, else not
// taken), c251.y the swatch's repeat. The swatch's own tint in the mask (c255.y c255.x c255.z for red, green, blue;
// 1 0.92198 0.859 on the island) has no place in ngl_vk.h and is left out (at most 0.03 of the mask). ok false (with
// why) when a step fails; the debug log says the numbers once.
struct ArmSkinPass {
  bool ok = false;
  const char* why = "";
  float edge_lift = 1.0f, tint[3] = {1.0f, 1.0f, 1.0f}, noise_mix = 0.0f, power = 30.0f, noise_repeat = 1.0f;
};
ArmSkinPass ReadArmSkinPass(const LookSource& look) {
  ArmSkinPass out;
  uint32_t w[32];
  const PassBinding binding = look.Binding();
  if (!binding.ok || binding.rows_at != kRowsViewModelFabric) {
    out.why = "its rows don't start at c18";
  } else if (!look.Literals(w)) {
    out.why = "its shader's numbers not read";
  } else if (w[12] != 0x40400000u || w[16] != 0 || w[17] != 0x3F800000u || w[18] != 0xBF000000u ||
             w[19] != 0x40000000u || w[22] != 0x3F000000u || w[23] != 0xBF800000u || w[27] != 0xBF800000u ||
             w[29] != 0x3F800000u) {
    out.why = "not the shape of CDBAC602's numbers";
  } else {
    float v[32];  // c248 .. c255
    std::memcpy(v, w, sizeof v);
    const bool sound = v[24] > 0.0f && v[24] < 4.0f && v[25] > 0.0f && v[25] < 4.0f && v[26] > 0.0f &&
                       v[26] < 4.0f && v[20] >= 0.0f && v[20] <= 1.0f && v[21] > 0.0f && v[21] < 1000.0f &&
                       v[13] > 0.0f && v[13] < 1000.0f;
    if (!sound) {
      out.why = "its numbers out of range";
    } else if (v[31] != v[21]) {
      out.why = "two highlight powers";
    } else {
      out.ok = true;
      out.edge_lift = v[24];
      std::memcpy(out.tint, v + 24, sizeof out.tint);
      out.noise_mix = v[20];
      out.power = v[21];
      out.noise_repeat = v[13];
    }
  }
  if (REXCVAR_GET(cod3_debug_ngl_side)) {
    static std::atomic<int> said{0};
    if (said.fetch_add(1, std::memory_order_relaxed) < 2) {
      std::string numbers;
      if (binding.ok && binding.rows_at == kRowsViewModelFabric && look.Literals(w)) {
        float v[32];
        std::memcpy(v, w, sizeof v);
        char item[96];
        for (int c = 0; c < 8; ++c) {
          std::snprintf(item, sizeof item, " c%d=(%.6g %.6g %.6g %.6g)", 248 + c, v[4 * c], v[4 * c + 1],
                        v[4 * c + 2], v[4 * c + 3]);
          numbers += item;
        }
      }
      REXLOG_INFO("cod3: ngl side: rn95a the arms' skin pass (node {:08X}{}): {}{}; numbers{}", look.node(),
                  look.ForTwin() ? ", drawn without shadows" : "",
                  out.ok ? "taken" : "not taken: ", out.why, numbers.empty() ? " not read" : numbers);
    }
  }
  return out;
}
// [acct2-bro] 2026-11-12 rn56a: the lightmapped world's bump as its pass has it (defined after PassPixelLiterals,
// whose way to the pass's pixel shader it shares). The pass's pixel shader must name NormalMap_Sampler and
// Normal_Scale in its own constant table: the plain world shaders (E72CD0D5E1523920, B2367F8011B6042A) read no
// normal map even when the material lists one, and the registers differ from one world shader to the next
// (Normal_Scale is c21 in 141294CDC7C97127, c23 in 478FCC79268D229F), so they are asked for by name and the scale is
// read from the register the table gives, as the pass binds it. ok false, with why, when a step fails.
struct WorldBumpPass {
  bool ok = false;
  const char* why = "";
  float normal_scale = 0.0f;
  float detail_scale = 0.0f, power = 0.0f;  // when named and read (0: not); for the log and the next steps
  bool detail = false;                       // the shader names DetailMap_Sampler
  uint32_t shader = 0;                       // the pixel shader's object
};
WorldBumpPass ReadWorldBumpPass(uint8_t* base, uint32_t node);
void LogWorldBumpPass(uint8_t* base, uint32_t node, uint32_t material, const WorldBumpPass& bump);
// [acct2-bro] 2026-11-11 rn50a: the Thompson's metal (pixel shader 687855C9BA600FC3, Mayenne; its listing is in the
// guns helper's dump, read whole). Its pass binds c16 the eye, c17 the cube's bias, c18-c20 a point light, the
// irradiance rows from c21, c30-c34 the sun's shadow map, c35 COD_SHADOW_PROJCOLOR and c36 Normal_Map_Depth; the
// material is compiled in (the block's 8 vectors are c248-c255):
//   c250 = (3, 2, -1, -14.9254)           .w: minus the rim's scale
//   c251 = (1.5, -0.122, 0.608, 1e-16)    .y: minus the rim's edge; .z: the mask's floor
//   c252 = (0.5, -0.5, 0, 1)              (the shadow map's coordinates)
//   c253 = (0.21, 0.5, 30, 0.4)           .x: the cube's blur; .z: the highlights' power; .w: the reflection's share
//   c254 = (0.28028, 0.301134, 0.392, 1)  the rim's color
//   c255 = (0.792, 0.732, 0.702, 0)       the hue on the base
// Its color (instructions 76-139): base x hue x light + (the sun's and the point light's highlights + 0.4 x the cube)
// x (the specular map + 0.608 + s x rim), s = t^2 (3 - 2t), t = saturate(14.9254 x (0.122 - N.V)): CFC45995's look
// with a grey floor and the rim added to it, where CFC45995 turns the base toward the rim (ngl_vk.h
// metal_mask_floor). No scratch map, no texture_brightness. Told by the numbers that give the shader its shape.
constexpr uint32_t kRowsMetalFloor = 21;
MetalPass ReadMetalFloorPass(uint8_t* base, const LookSource& look, const PassBinding& binding) {
  MetalPass out;
  uint32_t w[32];
  if (!look.Literals(w)) return out;
  // c250.xyz = (3, 2, -1), c251.w = 1e-16, c252 = (0.5, -0.5, 0, 1), c254.w = 1, c255.w = 0
  if (w[8] != 0x40400000u || w[9] != 0x40000000u || w[10] != 0xBF800000u || w[15] != 0x24E69595u ||
      w[16] != 0x3F000000u || w[17] != 0xBF000000u || w[18] != 0 || w[19] != 0x3F800000u || w[27] != 0x3F800000u ||
      w[31] != 0) {
    return out;
  }
  float v[32];  // c248 .. c255
  std::memcpy(v, w, sizeof v);
  const float scale = -v[11], edge = -v[13], floor = v[14], blur = v[20], power = v[22], reflection = v[23];
  if (!(scale > 0.0f) || !(scale < 1000.0f) || !(edge > -1.0f) || !(edge < 1.0f) || !(floor > 0.0f) ||
      !(floor < 4.0f) || !(blur >= 0.0f) || !(blur < 16.0f) || !(power > 0.0f) || !(power < 1000.0f) ||
      !(reflection >= 0.0f) || !(reflection < 16.0f)) {
    return out;
  }
  out.kind = kMetalFloor;
  out.brightness = 1.0f;
  out.reflection = reflection;
  out.power = power;
  out.blur = blur;
  out.rim_edge = edge;
  out.rim_scale = scale;
  out.mask_floor = floor;
  std::memcpy(out.rim, v + 24, sizeof out.rim);
  std::memcpy(out.hue, v + 28, sizeof out.hue);
  float bias = 0.0f;
  if (ReadBound(base, binding, 17, &bias, 1)) out.cube_bias = bias;
  out.sun_bound = look.SunColor(binding, 35, out.sun_color);
  float depth = 0.0f;  // [acct2-bro] 2026-11-12 rn51b: c36.x, its instruction 22 (the map's x and y times it)
  if (ReadBound(base, binding, 36, &depth, 1) && depth > 0.0f && depth < 64.0f) out.normal_depth = depth;
  out.ok = true;
  return out;
}
// [acct2-bro] 2026-11-12 rn51b: the M1 Garand's metal (Chambois; the owner 11-11 14:48: "the M1 garand's text on the
// gun is really hard to see"). Its two pixel shaders (their listings in the guns helper's dump, read) bind what
// CFC45995 binds up to c28 (c16 the eye, c17 the cube's bias, the irradiance rows from c19, c28 COD_SHADOW_PROJCOLOR)
// and then c29.x Normal_Map_Depth and c30.x the brightness; neither has a rim, a hue or a scratch map:
//   color = base x light + (the sun's and the point light's highlights + reflection x the cube) x the specular map
//   35841B3D12A90CA4: c254 = (2, -1, 0, 0), c255 = (0, 1, 1.5, 0.2): the reflection's share c255.w, the highlights'
//     power bound at c31.x, the cube read sharp;
//   CC31EB0C3D04DBEF: c253 = (2, -1, 0, 0), c254 = (1.5, 1e-16, 0.84, 14.85), c255 = (1.14, 14.85, 0, 1): the
//     reflection's share c254.z, the power c254.w, the cube read with its gradients spread by c255.x (a wide sheen).
// Their literal blocks hold 4 vectors (c252-c255). Drawn through the metal look with no rim (its color 0) and the
// mask's floor at next to nothing, which leaves the specular map alone as the mask (ngl_vk.h metal_mask_floor).
// [acct2-bro] 2026-11-22 rn112: the texture of a material's sampler named *metal_mask* (the Kar98k's second
// material), 0 when none. Not a specular map by its name in general (SpecularMapName): lent as the metal's mask only
// when the pass is drawn by a plain metal shader (MetalPlainNode), where the draw needs one.
uint32_t MetalMaskSampler(uint8_t* base, uint32_t material) {
  return TextureList(base, material).Named(base, "metal_mask");
}
bool MetalPlainShape(const uint32_t w[32], int* which) {
  if (w[0] == 0 && w[1] == 0 && w[2] == 0 && w[3] == 0 && w[4] == 0 && w[5] == 0 && w[6] == 0 && w[7] == 0 &&
      w[8] == 0x40000000u && w[9] == 0xBF800000u && w[10] == 0 && w[11] == 0 && w[12] == 0 && w[13] == 0x3F800000u &&
      w[14] == 0x3FC00000u) {
    *which = 1;  // 35841B3D12A90CA4's
    return true;
  }
  if (w[0] == 0 && w[1] == 0 && w[2] == 0 && w[3] == 0 && w[4] == 0x40000000u && w[5] == 0xBF800000u && w[6] == 0 &&
      w[7] == 0 && w[8] == 0x3FC00000u && w[9] == 0x24E69595u && w[14] == 0 && w[15] == 0x3F800000u) {
    *which = 2;  // CC31EB0C3D04DBEF's
    return true;
  }
  // [acct2-bro] 2026-11-22 rn110a: F9C0AC7881433385's (multiplayer's trench shotgun; ReadMetalPlainPass)
  if (w[0] == 0 && w[1] == 0 && w[2] == 0 && w[3] == 0 && w[4] == 0 && w[5] == 0 && w[6] == 0 && w[7] == 0 &&
      w[8] == 0xBF800000u && w[9] == 0x3F008081u && w[10] == 0 && w[11] == 0 && w[12] == 0 && w[13] == 0x3F800000u &&
      w[14] == 0x3FC00000u && w[15] == 0x24E69595u && REXCVAR_GET(cod3_debug_ngl_side_rn110)) {
    *which = 3;
    return true;
  }
  // [acct2-bro] 2026-11-22 rn112: 873FA02EF5630720's (multiplayer's Kar98k, its second material; ReadMetalPlainPass):
  // c252 = (0.2, 1, 1e-16, 0), c253 = (2, edge's scale, 0, -1), c254 = (1.5, -edge, .., ..), c255 = (rim, 3)
  if (w[0] == 0x3E4CCCCDu && w[1] == 0x3F800000u && w[2] == 0x24E69595u && w[3] == 0 && w[4] == 0x40000000u &&
      w[6] == 0 && w[7] == 0xBF800000u && w[8] == 0x3FC00000u && w[15] == 0x40400000u &&
      REXCVAR_GET(cod3_debug_ngl_side_rn112)) {
    *which = 4;
    return true;
  }
  return false;
}
MetalPass ReadMetalPlainPass(uint8_t* base, const LookSource& look, const PassBinding& binding) {
  MetalPass out;
  uint32_t w[32];
  int which = 0;
  if (!look.Literals(w) || !MetalPlainShape(w, &which)) return out;
  float v[16];  // c252 .. c255
  std::memcpy(v, w, sizeof v);
  float depth = 0.0f, brightness = 0.0f, power = 0.0f;
  float reflection = 0.0f, blur = 0.0f;
  // [acct2-bro] 2026-11-22 rn110a: multiplayer's trench shotgun (the allies' class 3 on mp_merv; the owner 11-22
  // 03:03: "Please continue with gun and first person models"): drawn dull by the plain shiny path, the game's bright
  // (x216's mk216b: the gun's box 13.66 from the game's picture, the other guns 2.6 to 8). Its pass binds c16 to c31
  // as the Garand's do, and its pixel shader F9C0AC7881433385 (x216's dump, its listing read) is 35841B3D's sum
  //   color = base x light + (the highlights + c29.x x the cube) x the specular map's color
  // with other numbers bound: c29.x the reflection's share, c30.x the highlights' power, c31.x the spread of the
  // cube's gradients (its names: Reflection_Blur, Specular_Power); no brightness, no Normal_Map_Depth, no rim, no hue.
  // Its literals: c254 = (-1, 0.50196, 0, 0): .x turns the normal map's two fetched halves into a signed pair, .y is
  // its alpha test's edge on the specular map's alpha (not drawn here: the draw's own alpha state stays as it is);
  // c255 = (0, 1, 1.5, 1e-16).
  // [acct2-bro] 2026-11-22 rn112: 873FA02EF5630720 (x218's dump, its listing read; its numbers at the Kar98k's
  // draws: x230). It binds c16 to c31 as the Garand's do, then c29.x the light's scale (on the base's light and on
  // the highlights, not on the cube), c30.x the reflection's share, c31.x the highlights' power; its literals:
  // c252.x the cube's gradients' spread (as CFC45995's blur), the rim t = saturate(-c253.y x (-c254.y - N.V)),
  // s = t^2 (3 - 2t), toward c255.xyz. Its mask is the metal mask plus the mask turned toward the rim by s:
  //   color = base x light x c29 + (c29 x the highlights + c30 x the cube) x (mask + mix(mask, rim, s))
  // drawn through the metal look with the mask as the scratch map too (mask + mask + rim x s: off from the game's
  // only by s x mask, at the edge). Its output's two lanes x 0.945 and 0.998 (c254.w, z) are left out.
  float rim_edge = 0.0f, rim_scale = 0.0f;
  if (which == 4) {
    if (!ReadBound(base, binding, 29, &brightness, 1) || !ReadBound(base, binding, 30, &reflection, 1) ||
        !ReadBound(base, binding, 31, &power, 1)) {
      return out;
    }
    blur = v[0];
    rim_edge = -v[9];
    rim_scale = -v[5];
    if (!(rim_edge > -1.0f) || !(rim_edge < 1.0f) || !(rim_scale > 0.0f) || !(rim_scale < 1000.0f)) return out;
  } else if (which == 3) {
    if (!ReadBound(base, binding, 29, &reflection, 1) || !ReadBound(base, binding, 30, &power, 1) ||
        !ReadBound(base, binding, 31, &blur, 1)) {
      return out;
    }
    brightness = 1.0f;
  } else if (!ReadBound(base, binding, 29, &depth, 1) || !ReadBound(base, binding, 30, &brightness, 1)) {
    return out;
  }
  if (which == 3 || which == 4) {
    // (their numbers are read above)
  } else if (which == 1) {
    reflection = v[15];
    if (!ReadBound(base, binding, 31, &power, 1)) return out;
  } else {
    reflection = v[10];
    power = v[11];
    blur = v[12];
  }
  if (!(brightness > 0.0f) || !(brightness < 64.0f) || !(reflection >= 0.0f) || !(reflection < 16.0f) ||
      !(power > 0.0f) || !(power < 1000.0f) || !(blur >= 0.0f) || !(blur < 16.0f)) {
    return out;
  }
  out.kind = kMetalPlain;
  out.brightness = brightness;
  out.reflection = reflection;
  out.power = power;
  out.blur = blur;
  out.hue[0] = out.hue[1] = out.hue[2] = 1.0f;
  out.rim[0] = out.rim[1] = out.rim[2] = 0.0f;
  out.rim_edge = 0.0f;
  out.rim_scale = 1.0f;
  out.mask_floor = 1.0e-6f;
  if (which == 4) {  // [acct2-bro] 2026-11-22 rn112: its rim, and its mask twice (the draw lends it as the scratch)
    std::memcpy(out.rim, v + 12, sizeof out.rim);
    out.rim_edge = rim_edge;
    out.rim_scale = rim_scale;
    out.mask_twice = true;
  }
  if (depth > 0.0f && depth < 64.0f) out.normal_depth = depth;
  float bias = 0.0f;
  if (ReadBound(base, binding, 17, &bias, 1)) out.cube_bias = bias;
  out.sun_bound = look.SunColor(binding, 28, out.sun_color);
  out.ok = true;
  return out;
}
// [acct2-bro] 2026-11-12 rn51b: whether a node's first pass is drawn by one of those two shaders (the draw asks before
// it has a cube for the pass)
bool MetalPlainNode(const LookSource& look) {
  uint32_t w[32];
  int which = 0;
  return look.Literals(w) && MetalPlainShape(w, &which);
}
// [acct2-bro] 2026-11-12 rn51b: the level's reflection cube, as the draws name it: the Garand's materials name no cube
// among their samplers (Garand_nrm_Texture, garand_COL_Texture, sten_SPEC_tga_Texture and the engine's own slot), yet
// the game draws them with the same 128 x 128 cube bound that the level's other shiny things have (rn49a's lines on
// Chambois: its fetch constant equals shader B0D2C2278FE3586C's). Kept from the last draws that named one (LentCubes): a gun
// metal's own (an environment cube beside a normal map) before the soldiers' eyes' and helmets' Reflection_Cube.
MetalPass ReadMetalPass(uint8_t* base, const LookSource& look) {
  MetalPass out;
  const PassBinding binding = look.Binding();
  // [acct2-bro] 2026-11-11 rn50a: (was one line: rows_at != kRowsMetal left here too) the Thompson's rows are at c21
  if (!binding.ok || !binding.values) return out;
#if defined(NGL_VK_METAL_MASK_FLOOR)
  if (binding.rows_at == kRowsMetalFloor && REXCVAR_GET(cod3_debug_ngl_side_metal_floor)) {
    return ReadMetalFloorPass(base, look, binding);
  }
#endif
  if (binding.rows_at != kRowsMetal) return out;
#if defined(NGL_VK_METAL_MASK_FLOOR)  // [acct2-bro] 2026-11-12 rn51b: the M1 Garand's two, before CFC45995's kin
  if (REXCVAR_GET(cod3_debug_ngl_side_metal_plain)) {
    const MetalPass plain = ReadMetalPlainPass(base, look, binding);
    if (plain.ok) return plain;
  }
#endif
  float brightness = 0.0f, reflection = 0.0f, power = 0.0f, hue[3] = {};
  float bias = 0.0f;
  // [rexglue-native thread2 helper] 2026-11-25 byname: every register below as the pass's own pixel shader names it,
  // the old fixed number when it doesn't (PassRegistersByName: identical wherever the table agrees). Which branch is
  // taken is still told by the binding's slots, as before. The names are the shaders' saved tables' (the work
  // folder's runs/rexglue-native-lvl-*/shots/ngl-side-*-ps-header.bin): the cube's bias is "zero" c17 in all of them.
  const PassRegisterWant bias_want[1] = {{"zero", 17}};
  uint32_t bias_at[1];
  look.Registers("metal bias", bias_want, 1, bias_at);
  if (ReadBound(base, binding, bias_at[0], &bias, 1)) out.cube_bias = bias;
  if (binding.slot[33] == 1) {  // [rexglue-native-guns] 5CA91BD2CD3CBA09
    float blur = 0.0f, tint[3] = {};
    // byname: 5CA91BD2 (alpha-tested, no shadow map; lvl-r-forest's draw31): Normal_Map_Depth c28, reflectivity c29,
    // Specular_Power c30, Reflection_Blur c31, _8_Value c32 (the specular map's tint), __19_COD_SHADOW_PROJCOLOR_cmn
    // c33. Its shadowed sibling (lvl-af-stbert's draw55; the same names one higher: __1_COD_SHADOW_PROJCOLOR_cmn c28,
    // Normal_Map_Depth c29 ... _8_Value c33) also binds c33 and was read at 5CA91BD2's numbers (Normal_Map_Depth taken
    // for the reflection).
    const PassRegisterWant want[4] = {
        {"reflectivity", 29}, {"Specular_Power", 30}, {"Reflection_Blur", 31}, {"Value", 32}};
    uint32_t at[4];
    look.Registers("metal alpha-tested", want, 4, at);
    if (!ReadBound(base, binding, at[0], &reflection, 1) || !ReadBound(base, binding, at[1], &power, 1) ||
        !ReadBound(base, binding, at[2], &blur, 1) || !ReadBound(base, binding, at[3], tint, 3) || !(power > 0.0f) ||
        !(power < 1000.0f) || !(reflection >= 0.0f) || !(reflection < 16.0f) || !(blur >= 0.0f) || !(blur < 16.0f)) {
      return out;
    }
    out.kind = kMetalAlphaTested;
    out.brightness = 1.0f;
    out.reflection = reflection * (tint[0] + tint[1] + tint[2]) / 3.0f;  // its tint's mean on the mask
    out.power = power;
    out.blur = blur;
    out.rim_edge = 2.0f;
    out.rim_scale = 1000.0f;
    out.rim[0] = out.rim[1] = out.rim[2] = 0.0f;
    out.ok = true;
    return out;
  }
  // byname: the compiled-in ones (D680A2FF, 565BDF86; lvl-r-forest's front3): __1_COD_SHADOW_PROJCOLOR_cmn c28,
  // texture_brightness c29
  const PassRegisterWant compiled_want[2] = {{"COD_SHADOW_PROJCOLOR", 28}, {"texture_brightness", 29}};
  uint32_t compiled_at[2] = {28, 29};
  if (binding.slot[30] != 1) look.Registers("metal compiled-in", compiled_want, 2, compiled_at);
  // [rexglue-native-guns] compiled in
  if (binding.slot[30] != 1 && ReadBound(base, binding, compiled_at[1], &brightness, 1)) {
    const MetalCompiledIn& n = kMetalCompiledInNumbers;
    out.kind = kMetalCompiledIn;
    out.brightness = brightness;
    out.reflection = n.reflection;
    out.power = n.power;
    std::memcpy(out.hue, n.hue, sizeof out.hue);
    out.rim_edge = n.rim_edge;
    out.rim_scale = n.rim_scale;
    std::memcpy(out.rim, n.rim, sizeof out.rim);
    out.blur = n.blur;
    // [acct2-bro] 2026-11-11 rn50a: each compiled-in shader carries its own material, and the table above is the
    // bound material's (0.25, 35). D680A2FF7F96DC2E (the Forest's Springfield) as the game's GPU held it (the guns
    // helper's rn49a line; the block's last 5 vectors): c251 = (1e-16, -1, 2, 0) c252 = (0, 1, 1.5, -0.337) c253 =
    // (0.13, 55, 0.2, 0) c254 = (1.122, 1.04858, 1.04683, -3.5461) c255 = (0.294168, 0.316163, 0.412, 3): CFC45995's
    // literals with the blur, SpecularPower, Reflection_Amt and Metal_Hue set among them. 565BDF8642BC64BC (nightd's
    // gun; its listing in the guns helper's dump, the lines that use its numbers read): c250 = (0.13, 40, -14.9254,
    // 1.6) the blur, the highlights' power, minus the rim's scale, the normal map's depth; c251 = (0, 1, 0.18, 40) .z
    // the reflection's share; c252 = (-1, -0.5, 1.5, -0.122) .w minus the rim's edge; c253 = (0.792, 0.732, 0.702, 0)
    // the hue; c254 = (1e-16, 0, 0, 0); c255 = (0.28028, 0.301134, 0.392, 3) the rim. Its mask is CFC45995's (the base
    // turned toward the rim). Taken from the pass's own shader when it has one of the two shapes; else the table.
    // 565BDF86's only at cod3_debug_ngl_side_metal_own_numbers 2: on nightd (build b5, two runs each way, the gun's
    // middle, mean difference to the game's picture) its own numbers measure 9.0 against the table's 7.2, the metal
    // darker (35.7 of 255 against 38.0; the game's 41.6) and its bursts flicker more: something else of that pass is
    // not drawn yet (its Normal_Map_Depth 1.6 is one candidate), and the table's wider rim hides part of it.
    // [acct2-bro] 2026-11-12 rn53a: two parts of that pass were not drawn: its mask's second texture (the shader
    // adds tf5 and tf6; the Sten's material names no scratch map: MetalSecondMask) and its normal map's depth
    // (own_depth below). With both in, its own numbers are on by default (the switch's 2).
    const int own = REXCVAR_GET(cod3_debug_ngl_side_metal_own_numbers);
    uint32_t w[32];
    if (own >= 1 && look.Literals(w)) {
      float v[32];  // c248 .. c255
      std::memcpy(v, w, sizeof v);
      float own_edge = 0.0f, own_blur = -1.0f, own_power = 0.0f, own_reflection = -1.0f, own_scale = 0.0f;
      // [acct2-bro] 2026-11-12 rn53a: 565BDF86's normal map depth. Its c250.w (1.6) multiplies the map's x and y as
      // fetched less 0.5 (instructions 23 and 25), so on the signed x and y, which ngl_vk scales, it is half: 0.8
      float own_depth = 0.0f;
      const float* own_hue = nullptr;
      const float* own_rim = v + 28;  // c255 in both
      if (w[12] == 0x24E69595u && w[13] == 0xBF800000u && w[14] == 0x40000000u && w[16] == 0 && w[17] == 0x3F800000u &&
          w[18] == 0x3FC00000u && w[23] == 0 && w[31] == 0x40400000u) {  // D680A2FF7F96DC2E's shape
        own_edge = -v[19];
        own_blur = v[20];
        own_power = v[21];
        own_reflection = v[22];
        own_scale = -v[27];
        own_hue = v + 24;
      } else if (own >= 2 && w[12] == 0 && w[13] == 0x3F800000u && w[16] == 0xBF800000u && w[17] == 0xBF000000u &&
                 w[18] == 0x3FC00000u && w[23] == 0 && w[24] == 0x24E69595u && w[31] == 0x40400000u) {
        own_blur = v[8];  // 565BDF8642BC64BC's shape
        own_power = v[9];
        own_scale = -v[10];
        own_reflection = v[14];
        own_edge = -v[19];
        own_hue = v + 20;
        own_depth = v[11] * 0.5f;  // [acct2-bro] 2026-11-12 rn53a
      }
      if (own_hue && own_edge > -1.0f && own_edge < 1.0f && own_blur >= 0.0f && own_blur < 16.0f && own_power > 0.0f &&
          own_power < 1000.0f && own_reflection >= 0.0f && own_reflection < 16.0f && own_scale > 0.0f &&
          own_scale < 1000.0f) {
        out.rim_edge = own_edge;
        out.blur = own_blur;
        out.power = own_power;
        out.reflection = own_reflection;
        out.rim_scale = own_scale;
        std::memcpy(out.hue, own_hue, sizeof out.hue);
        std::memcpy(out.rim, own_rim, sizeof out.rim);
        if (own_depth > 0.0f && own_depth < 16.0f) out.normal_depth = own_depth;  // [acct2-bro] rn53a
      }
    }
    out.sun_bound = look.SunColor(binding, compiled_at[0], out.sun_color);  // byname
    out.ok = true;
    return out;
  }
  // [acct2-bro] 2026-11-22 rn110b: the trench shotgun's second metal material in multiplayer (its normal map
  // "shotgun_N1_Texture", rn110a): the pass binds c29 to c31 and no c32, and its pixel shader 7D92D3630805B183 (x216's
  // dump, its last 40 lines read) is 565BDF86's look with its numbers compiled in and two tints bound in place of the
  // compiled-in hue: c29.x the brightness (on every light term), c30 Diff_Tint (on the color map), c31 Spec_tint (on
  // the mask times reflection and highlights). Its literals, the block's last 5 vectors: c251 = (0, 1, -1, -14.925)
  // .w minus the rim's scale; c252 = (0.18, 40, 1.5, 1e-16) the reflection's share and the highlights' power; c253 =
  // (1e-16, -0.122, 0.13, 40) .y minus the rim's edge, .z the blur; c254 = (2, 0, 0, 0); c255 = (0.28028, 0.301134,
  // 0.392, 3) the rim. Spec_tint is drawn as the hue; Diff_Tint has no place of its own in the metal look, so its
  // mean goes into the brightness (exact for a gray tint; the line below says what it is).
  {
    uint32_t w[32];
    float tint_diffuse[3] = {}, tint_specular[3] = {}, none[3] = {};
    const bool rn110 = REXCVAR_GET(cod3_debug_ngl_side_rn110);
    // [acct2-bro] 2026-11-22 rn110c: the MP44 in multiplayer (the axis' class 2; drawn by the plain shiny path with
    // a far stronger reflection than the game's: x216's 13.36). Its pass binds c16 to c28 from the scene and the
    // material and nothing of the material after (c29 to c31 come from another slot), and its pixel shader
    // 23D86BF4054BAF80 (x218's dump, the lines that use its numbers read) is CFC45995's kin with every number
    // compiled in and no brightness: c251 = (2, 1, 0, 0); c252 = (3, -1, -4.717, 0.35) .z minus the rim's scale, .w
    // the blur; c253 = (1.5, 1e-16, -0.212, 0.835) .z minus the rim's edge; c254 = (0.2185, 0.2348, 0.306, 0) the
    // rim; c255 = (0.9748, 0.945, 40, 0.3) .z the highlights' power, .w the reflection's share (.x and .y scale two
    // of the color map's channels by a few percent: not drawn). Its mask adds two textures (tf5 and tf6), as
    // 565BDF86's (MetalSecondMask takes the second for this kind).
    if (rn110 && binding.slot[29] != 1 && look.Literals(w) && w[12] == 0x40000000u &&
        w[13] == 0x3F800000u && w[14] == 0 && w[15] == 0 && w[16] == 0x40400000u && w[17] == 0xBF800000u &&
        w[20] == 0x3FC00000u && w[21] == 0x24E69595u && w[27] == 0) {
      float v[32];  // c248 .. c255
      std::memcpy(v, w, sizeof v);
      const float own_scale = -v[18], own_blur = v[19], own_edge = -v[22], own_power = v[30], own_reflection = v[31];
      if (own_scale > 0.0f && own_scale < 1000.0f && own_blur >= 0.0f && own_blur < 16.0f && own_edge > -1.0f &&
          own_edge < 1.0f && own_power > 0.0f && own_power < 1000.0f && own_reflection >= 0.0f &&
          own_reflection < 16.0f) {
        out.kind = kMetalCompiledIn;
        out.brightness = 1.0f;
        out.reflection = own_reflection;
        out.power = own_power;
        out.blur = own_blur;
        out.rim_edge = own_edge;
        out.rim_scale = own_scale;
        out.hue[0] = out.hue[1] = out.hue[2] = 1.0f;
        std::memcpy(out.rim, v + 24, sizeof out.rim);
        out.sun_bound = look.SunColor(binding, 28, out.sun_color);
        out.ok = true;
        return out;
      }
    }
    if (rn110 && binding.slot[30] == 1 && look.Literals(w) && w[12] == 0 && w[13] == 0x3F800000u &&
        w[14] == 0xBF800000u && w[19] == 0x24E69595u && w[20] == 0x24E69595u && w[24] == 0x40000000u &&
        w[31] == 0x40400000u && ReadBound(base, binding, 29, &brightness, 1) &&
        ReadBound(base, binding, 30, tint_diffuse, 3) && ReadBound(base, binding, 31, tint_specular, 3) &&
        !ReadBound(base, binding, 32, none, 3)) {
      float v[32];  // c248 .. c255
      std::memcpy(v, w, sizeof v);
      const float diffuse = (tint_diffuse[0] + tint_diffuse[1] + tint_diffuse[2]) / 3.0f;
      const float own_reflection = v[16], own_power = v[17], own_edge = -v[21], own_blur = v[22], own_scale = -v[15];
      if (brightness > 0.0f && brightness < 64.0f && diffuse > 0.0f && diffuse < 16.0f && own_reflection >= 0.0f &&
          own_reflection < 16.0f && own_power > 0.0f && own_power < 1000.0f && own_edge > -1.0f && own_edge < 1.0f &&
          own_blur >= 0.0f && own_blur < 16.0f && own_scale > 0.0f && own_scale < 1000.0f) {
        out.kind = kMetalCompiledIn;
        out.brightness = brightness * diffuse;
        out.reflection = own_reflection;
        out.power = own_power;
        out.blur = own_blur;
        out.rim_edge = own_edge;
        out.rim_scale = own_scale;
        std::memcpy(out.hue, tint_specular, sizeof out.hue);
        std::memcpy(out.rim, v + 28, sizeof out.rim);
        out.sun_bound = look.SunColor(binding, 28, out.sun_color);
        out.ok = true;
        if (REXCVAR_GET(cod3_debug_ngl_side)) {
          static std::atomic<int> said{0};
          if (said.fetch_add(1, std::memory_order_relaxed) < 2) {
            REXLOG_INFO("cod3: ngl side: rn110b gun metal with two tints (node {:08X}): brightness {:.4g}, Diff_Tint "
                        "{:.3f} {:.3f} {:.3f}, Spec_tint {:.3f} {:.3f} {:.3f}", look.node(), brightness, tint_diffuse[0],
                        tint_diffuse[1], tint_diffuse[2], tint_specular[0], tint_specular[1], tint_specular[2]);
          }
        }
        return out;
      }
    }
    brightness = 0.0f;
  }
  // byname: CFC45995 (the Springfield, the BREN; lvl-al-mace2's model3): __1_COD_SHADOW_PROJCOLOR_cmn c28,
  // texture_brightness c29, Reflection_Amt c30, SpecularPower c31, Metal_Hue__warm_or_cold_ c32
  const PassRegisterWant want[5] = {{"COD_SHADOW_PROJCOLOR", 28}, {"texture_brightness", 29}, {"Reflection_Amt", 30},
                                    {"SpecularPower", 31}, {"Metal_Hue__warm_or_cold_", 32}};
  uint32_t at[5];
  look.Registers("metal", want, 5, at);
  if (!ReadBound(base, binding, at[1], &brightness, 1) || !ReadBound(base, binding, at[2], &reflection, 1) ||
      !ReadBound(base, binding, at[3], &power, 1) || !ReadBound(base, binding, at[4], hue, 3)) {
    return out;
  }
  out.kind = kMetalBound;  // [rexglue-native-guns]
  out.brightness = brightness;
  out.reflection = reflection;
  out.power = power;
  std::memcpy(out.hue, hue, sizeof hue);
  out.sun_bound = look.SunColor(binding, at[0], out.sun_color);  // byname
  out.ok = true;
  return out;
}

// [rexglue-native] 2026-11-09 rn36: the vehicles' detail-mapped metal (The Mace's tank body: "sherman_firefly_c" with
// "v_metal_detail01_n" as its Detail_Texture; rn35b's host-draw log). The game draws it with C90DF51FF5AAF4F8 in the
// sun's shadow range and with 8E7F713B9E3C1FAD beyond it (rn9/dump), both taking the irradiance rows from c18 and the
// rest from the state's value block (slot 1):
//   C90DF51F: c27 position_Light0, c28 __1_COD_SHADOW_PROJCOLOR_cmn, c29 COD_SHADOW_FARZ, c30 COD_SHADOW_GREYLEVEL,
//             c31 the detail's repeat, c32 its z scale, c33 the normal map's z scale, c34 the highlights' power;
//   8E7F713B: c27 the detail's repeat, c28 its z scale, c29 the normal map's z scale, c30 the power, c31 the sun's place
//             (10^6 units off), c32 its color; no shadow, floor or fade.
// rn35b's values: (847 -5506 980), (0.905 0.868 0.749), 0.001, 0.4, 15.2, 1, 1, 30; beyond it: 15.2, 1, 1, 30,
// (852868 -150384 500000), (1.320 1.222 0.983). The two are told apart by c31: the sun's place is far off (over 10^4
// units), the repeat isn't. ok when every one of them is bound to the value block and read.
// rn37: a scalar's other three lanes in the value block hold the heap's fill (0xCDCDCDCD, -4.3e8 as a float; rn35b's
// GPU c31 of C90DF51F: (15.2 -4.316e8 -4.316e8 -4.316e8)), so rn36 took that c31 for a sun's place 4.3e8 units off and
// read the shadowed pass as 8E7F713B's (repeat 847.5, power 0.4). A place now needs all three parts written, and
// every value read is checked for its range: a sun's color 0 to 64 (as StateSun's), the z scales 0 to 16, the repeat
// and the power 0 to 1000; when one is out of it the draw stays bumped as before.
constexpr uint32_t kRowsDetail = 18;
constexpr float kSunPlaceFar = 1e4f;
constexpr uint32_t kValueFill = 0xCDCDCDCD;  // as StateSun's kUnwrittenFill (rn18)
bool FillValue(float v) {
  uint32_t bits;
  std::memcpy(&bits, &v, sizeof bits);
  return bits == kValueFill;
}
struct DetailPass {
  bool ok = false;
  bool shadowed = false;  // C90DF51F (in the sun's shadow range); else 8E7F713B
  float repeat = 1.0f, detail_scale = 1.0f, normal_scale = 1.0f, power = 30.0f;
  float sun_color[3] = {}, sun_place[3] = {};
  float shadow_fade = 0.0f, shadow_floor = 0.0f;
};
DetailPass ReadDetailPass(uint8_t* base, uint32_t node) {
  DetailPass out;
  const PassBinding binding = ReadPassBinding(base, node);
  if (!binding.ok || binding.rows_at != kRowsDetail || !binding.values) return out;
  float c31[3] = {};
  if (!ReadBound(base, binding, 31, c31, 3)) return out;
  const bool beyond = !FillValue(c31[0]) && !FillValue(c31[1]) && !FillValue(c31[2]) &&
                      std::sqrt(c31[0] * c31[0] + c31[1] * c31[1] + c31[2] * c31[2]) > kSunPlaceFar;  // rn37
  float repeat = 0.0f, detail_scale = 0.0f, normal_scale = 0.0f, power = 0.0f;
  if (beyond) {
    if (!ReadBound(base, binding, 27, &repeat, 1) || !ReadBound(base, binding, 28, &detail_scale, 1) ||
        !ReadBound(base, binding, 29, &normal_scale, 1) || !ReadBound(base, binding, 30, &power, 1) ||
        !ReadBound(base, binding, 32, out.sun_color, 3)) {
      return out;
    }
    std::memcpy(out.sun_place, c31, sizeof c31);
  } else {
    float fade = 0.0f, floor = 0.0f;
    if (!ReadBound(base, binding, 27, out.sun_place, 3) || !ReadBound(base, binding, 28, out.sun_color, 3) ||
        !ReadBound(base, binding, 29, &fade, 1) || !ReadBound(base, binding, 30, &floor, 1) ||
        !ReadBound(base, binding, 32, &detail_scale, 1) || !ReadBound(base, binding, 33, &normal_scale, 1) ||
        !ReadBound(base, binding, 34, &power, 1)) {
      return out;
    }
    repeat = c31[0];
    out.shadowed = true;
    out.shadow_fade = fade;
    out.shadow_floor = floor;
  }
  if (!(repeat > 0.0f && repeat < 1000.0f && power > 0.0f && power < 1000.0f)) return out;
  // rn37: the rest in range too (and none of it the fill)
  constexpr float kMostScale = 16.0f, kMostColor = 64.0f;
  if (!(detail_scale >= 0.0f && detail_scale <= kMostScale && normal_scale >= 0.0f && normal_scale <= kMostScale)) {
    return out;
  }
  for (int i = 0; i < 3; ++i) {
    if (!(out.sun_color[i] >= 0.0f && out.sun_color[i] <= kMostColor) || FillValue(out.sun_place[i])) return out;
  }
  if (out.shadowed && !(out.shadow_fade >= 0.0f && out.shadow_fade < 1.0f && out.shadow_floor >= 0.0f &&
                        out.shadow_floor <= 1.0f)) {
    return out;
  }
  out.repeat = repeat;
  out.detail_scale = detail_scale;
  out.normal_scale = normal_scale;
  out.power = power;
  out.ok = true;
  return out;
}

// [rexglue-native] 2026-11-10 rn39: the vehicles' bumped parts with a specular map (The Mace's tank treads
// "sherman_tread_c" and wheels "sherman_wheel1_c" / "sherman_wheel2_c"; rn35b's host-draw log). The game draws them
// with five pixel shaders, all reading the nine irradiance rows (the light block's +0xF0) and the rest from the state's
// value block (slot 1), all from the shaders' microcode (work folder acct2-bro-shaders/shader_<hash>.ucode.frag) or,
// for the last, its pass's binding (rn39c's log):
//   - B2E0DA0062DFF88D (treads; vertex shader FD1BB8BC812AA146): rows from c18; c16 / c17 the nearest point light's
//     place and color, c27 position_Light0, c28 __1_COD_SHADOW_PROJCOLOR_cmn, c29 COD_SHADOW_FARZ, c30
//     COD_SHADOW_GREYLEVEL, c31.x the normal map's scale, c32.x the highlights' power. The shadow: 3 x 3 point reads
//     of the sun's depth map weighted by the quadratic B-spline of the read's fraction (instructions 12-22, 35-55,
//     63; c254 (0.5 -1 0 1)), s = how much of the sun reaches the pixel; the sun = max(mix(s x c28, 1,
//     saturate(the view depth x c29.x)), c30.x) (61, 65, 68-69, 73).
//   - 9A3D3175A6CAFE56 (the near tank's treads; vertex shader 38632A02D1F31F15; the pass the native side reads for
//     them, rn39's log): rows from c20; c16 the eye's place, c17 / c18.x / c19 the nearest point light's place,
//     1 / range and color, c29-c32 the shadow map's matrix (the shadow's place taken per pixel), c33 position_Light0,
//     c34 PROJCOLOR, c35.x the normal map's scale, c36.x the power. The shadow: 2 x 2 point reads, bilinear weights
//     (21-24, 30, 57-59); the sun = s x c34, no floor or fade (69). Its color map is alpha-tested and read at the
//     coordinates plus a second set (the treads' scroll, 8): not drawn natively yet.
//   - 7D4E7CAD9503762D (the wheels; vertex shader 7DBF6C7381AFF923): rows from c18; c16 / c17 the nearest point light,
//     c27 position_Light0, c28 PROJCOLOR, c29.x the normal map's scale, c30.x the power. The shadow as 9A3D3175's
//     (23-26, 31, 48, 55); the sun = s x c28, no floor or fade (65). Its color map is alpha-tested and turned about
//     its middle by the wheel's angle (8-15): not drawn natively yet.
//   - beyond the sun's shadow range (rn39c: at The Mace's frame 2900 the sun's place in the value block was 852868
//     -150384 500000, 10^6 units off, a sun from a fixed way), the wheels' and treads' passes are bound without a
//     shadow: BA59B7419D390DB8 (the wheels; its color map turned and alpha-tested as 7D4E7CAD's) and
//     E470EE60FDF3D47D, rows from c18, c27.x the normal map's scale, c28.x the power, c29 position_Light0, c30
//     PROJCOLOR (their instructions 11 / 26, 20 / 35, 39 / 63, 43 / 67), no shadow, floor or fade; and the treads'
//     unshadowed pass (compiled at 8272C800, rows from c20 and the eye at c16 as 9A3D3175's): c29 and c30 from the
//     value block's +FB0 and +1140 (9A3D3175's c35 and c36 there, the scale and the power), c31 and c32 from +1700
//     and +17C0 (the far sun's place and color).
// In all of them: the normal map's x and y times the scale, z = sqrt(|1 - x^2 - y^2|) of the unscaled ones; the light =
// the nine rows + N.L x the sun + N.L x the point light (its color x its falloff); the highlights = (the sun x (N.H)^p
// + the point light x (N.H')^p) x the specular map, H toward the eye's own place; out = the light x the color map +
// the highlights (no doubling, nothing held to 1).
// They are told apart by the pass's binding (VehicleLayout): rows from c20 with c33-c36 bound (9A3D3175; the soldiers'
// skin 3949D29E09A78AA1 binds the same registers, but its materials have a Noise_Swatch and are taken before this) or
// with c29-c32 bound and not c33 (the treads' unshadowed pass); rows from c18 with c31 and c32 bound (B2E0DA00), or
// with c27-c30 bound and not c31, where c27 is a place (7D4E7CAD) or a scalar whose other three lanes hold the heap's
// fill (BA59B741 / E470EE60; rn37's test). The detail-mapped metal (C90DF51F, also from c18) is taken before this. ok
// when every register is bound to the value block, read and in its range (as ReadDetailPass's, and a power of 1 or
// more). (rn39b also wanted the sun's place within 10^5 units of the object, which turned down every one of them
// whenever the game's sun was the far one: rn39c.)
struct VehicleRegisters {
  const char* shader;
  uint32_t place, color;   // position_Light0, PROJCOLOR
  uint32_t fade, floor;    // COD_SHADOW_FARZ, COD_SHADOW_GREYLEVEL (0: none)
  uint32_t scale, power;   // the normal map's scale, the highlights' power
  // rn46m, the props only (0: none): the maps' repeat, the overlay's scale, its turn and its key color
  uint32_t repeat = 0, overlay_scale = 0, overlay_turn = 0, overlay_key = 0;
};
constexpr VehicleRegisters kVehicleTreadsB2E0 = {"B2E0DA0062DFF88D", 27, 28, 29, 30, 31, 32};
constexpr VehicleRegisters kVehicleWheels7D4E = {"7D4E7CAD9503762D", 27, 28, 0, 0, 29, 30};
constexpr VehicleRegisters kVehicleBeyondBA59 = {"BA59B7419D390DB8 / E470EE60FDF3D47D", 29, 30, 0, 0, 27, 28};
constexpr VehicleRegisters kVehicleTreads9A3D = {"9A3D3175A6CAFE56", 33, 34, 0, 0, 35, 36};
constexpr VehicleRegisters kVehicleTreadsBeyond = {"the treads' unshadowed pass (rows from c20)", 31, 32, 0, 0, 29, 30};
constexpr uint32_t kRowsVehicleNear = 20;  // 9A3D3175's and the treads' unshadowed pass's
// rn46m: the props (cod3_debug_ngl_side_props). 9960D40B's registers are read at its draws (rn46w); the pass without
// the sun's shadow binds the same value-block offsets to other registers (rn46k's lines: its c27-c32 are +0xB30,
// +0xE70, +0xF30, +0x1350, +0x14F0, +0x15C0, the shadowed pass's c29-c34; its c33 / c34 the sun's place and color),
// its own shader not read yet.
constexpr VehicleRegisters kProp9960 = {"9960D40B0F3CECA1 (the props, standard_18)", 27, 28, 0, 0, 30, 31,
                                        29, 32, 33, 34};
constexpr VehicleRegisters kPropBeyond = {"the props' pass without the sun's shadow (NoShadows_18)", 33, 34, 0, 0,
                                          28, 29, 27, 30, 31, 32};
const VehicleRegisters* VehicleLayout(uint8_t* base, const PassBinding& binding) {
  const auto bound = [&](uint32_t first, uint32_t last) {
    for (uint32_t c = first; c <= last; ++c) {
      if (binding.slot[c] != 1) return false;
    }
    return true;
  };
  if (binding.rows_at == kRowsDetail) {
    if (bound(31, 32)) return &kVehicleTreadsB2E0;
    if (!bound(27, 30) || binding.slot[31] == 1) return nullptr;
    float c27[3] = {};
    if (!ReadBound(base, binding, 27, c27, 3)) return nullptr;
    return FillValue(c27[1]) && FillValue(c27[2]) ? &kVehicleBeyondBA59 : &kVehicleWheels7D4E;
  }
  if (binding.rows_at == kRowsVehicleNear) {
    if (bound(33, 36)) return &kVehicleTreads9A3D;
    if (bound(29, 32) && binding.slot[33] != 1) return &kVehicleTreadsBeyond;
  }
  return nullptr;
}
// rn46m: the props' pass: rows from c18, c27-c34 filled from the value block and c35 not, and the effect's own name
// (the tank's treads, B2E0DA00, bind c27-c32 there; the name tells the props' two passes apart)
const VehicleRegisters* PropLayout(uint8_t* base, const PassBinding& binding, uint32_t node) {
  if (!REXCVAR_GET(cod3_debug_ngl_side_props) || binding.rows_at != kRowsDetail) return nullptr;
  for (uint32_t c = 27; c <= 34; ++c) {
    if (binding.slot[c] != 1) return nullptr;
  }
  if (binding.slot[35] == 1) return nullptr;
  const std::string effect = PassEffect(base, node);
  if (effect == "standard_18") return &kProp9960;
  if (effect == "NoShadows_18") return &kPropBeyond;
  return nullptr;
}
// (rn39c: why is set whenever ok is false, and the numbers as far as they were read, for the debug log)
struct VehiclePass {
  bool ok = false;
  const char* shader = "";
  const char* why = "";
  uint32_t rows_at = 0;
  float away = 0.0f;  // the sun's place from the object
  float normal_scale = 1.0f, power = 30.0f;
  float sun_color[3] = {}, sun_place[3] = {};
  float shadow_fade = 0.0f, shadow_floor = 0.0f;
  // rn46m: a prop's (PropLayout): its overlay's scale (0: none), its turn (in turns) and its key color
  bool prop = false;
  float overlay_scale = 0.0f, overlay_turn = 0.0f, overlay_key[3] = {};
};
VehiclePass ReadVehiclePass(uint8_t* base, uint32_t node, uint32_t object) {
  VehiclePass out;
  const PassBinding binding = ReadPassBinding(base, node);
  out.rows_at = binding.rows_at;
  if (!binding.ok || !binding.values || !Readable(object + 0x38)) {
    out.why = "the pass's binding or values can't be read";
    return out;
  }
  const VehicleRegisters* registers = PropLayout(base, binding, node);  // rn46m
  if (!registers) registers = VehicleLayout(base, binding);
  if (!registers) {
    out.why = "not bound as any of the five, nor as a prop";
    return out;
  }
  out.shader = registers->shader;
  float place[3] = {}, color[3] = {}, fade = 0.0f, floor = 0.0f, normal_scale = 0.0f, power = 0.0f;
  if (!ReadBound(base, binding, registers->place, place, 3) || !ReadBound(base, binding, registers->color, color, 3) ||
      !ReadBound(base, binding, registers->scale, &normal_scale, 1) ||
      !ReadBound(base, binding, registers->power, &power, 1)) {
    out.why = "a register isn't bound to the value block, or isn't a number";
    return out;
  }
  if (registers->fade && (!ReadBound(base, binding, registers->fade, &fade, 1) ||
                          !ReadBound(base, binding, registers->floor, &floor, 1))) {
    out.why = "the fade or the floor isn't bound to the value block, or isn't a number";
    return out;
  }
  if (registers->repeat) {  // rn46m: a prop's own numbers
    float repeat = 0.0f, overlay_scale = 0.0f, overlay_turn = 0.0f, key[3] = {};
    if (!ReadBound(base, binding, registers->repeat, &repeat, 1) ||
        !ReadBound(base, binding, registers->overlay_scale, &overlay_scale, 1) ||
        !ReadBound(base, binding, registers->overlay_turn, &overlay_turn, 1) ||
        !ReadBound(base, binding, registers->overlay_key, key, 3)) {
      out.why = "a prop's repeat, overlay scale, turn or key isn't bound to the value block, or isn't a number";
      return out;
    }
    out.overlay_scale = overlay_scale;
    out.overlay_turn = overlay_turn;
    std::memcpy(out.overlay_key, key, sizeof key);
    // every prop read has repeat 1 (rn46k, rn46w); another one isn't drawn so yet (the maps' coordinates)
    if (repeat != 1.0f) {
      out.why = "a prop with a repeat other than 1";
      return out;
    }
    if (!(overlay_scale >= 0.0f && overlay_scale <= 256.0f) || !(std::fabs(overlay_turn) <= 256.0f) ||
        !(key[0] >= 0.0f && key[0] <= 1.0f && key[1] >= 0.0f && key[1] <= 1.0f && key[2] >= 0.0f && key[2] <= 1.0f)) {
      out.why = "a prop's overlay scale, turn or key out of its range";
      return out;
    }
    out.prop = true;
  }
  std::memcpy(out.sun_place, place, sizeof place);
  std::memcpy(out.sun_color, color, sizeof color);
  out.shadow_fade = fade;
  out.shadow_floor = floor;
  out.normal_scale = normal_scale;
  out.power = power;
  constexpr float kMostScale = 16.0f, kMostColor = 64.0f;
  float away = 0.0f;
  for (int i = 0; i < 3; ++i) {
    if (FillValue(place[i]) || !(color[i] >= 0.0f && color[i] <= kMostColor)) {
      out.why = "the sun's place is the heap's fill, or its color is out of range";
      return out;
    }
    const float part = place[i] - g::ReadF32(base, object + 0x30 + 4 * i);
    away += part * part;
  }
  out.away = std::sqrt(away);
  if (!std::isfinite(out.away) || !(fade >= 0.0f && fade < 1.0f) || !(floor >= 0.0f && floor <= 1.0f) ||
      !(normal_scale >= 0.0f && normal_scale <= kMostScale) || !(power >= 1.0f && power < 1000.0f)) {
    out.why = "a value out of its range";
    return out;
  }
  out.ok = true;
  return out;
}
// [acct2-bro] 2026-11-15 rn99a: the K98 shader (its pixel shader BDA4BB849BDF0C39, vertex shader 21EE1D97381652BD:
// the Kar98k, and the BAR's wood on the island; samplers k98_Norm_Texture, k98_diffuse_Texture, k98_Spec_Texture).
// From its instructions and the game's own constants at its draws (t158, the island): the nine rows from c18; c27 the
// sun's color (shadowed by the game's map, tf1); c28.x the highlights' power (80); c29 a tint on the color map where
// the surface faces the eye (1.461 1.183 1.031: x c29 facing, x 1 edge-on, by a smoothstep of clamp((N.E - 0.29) x
// -4.1841, 0, 1)); c30 the specular map's scale (0.412 0.374 0.298); its literal c254.z, 1.5, on the whole light and
// on the highlights; the normal map unscaled; two highlights (the sun, the nearest point light c17) toward the eye's
// own place (c16). Its binding has the wheels' shape (7D4E7CAD: rows from c18, c27-c30 bound to the value block, c31
// not), so it is told apart by c28, a scalar here (lanes y and z the heap's fill) and a color there. The sun's place
// is its vertex shader's c29 when that is bound to the value block. ok when every number is in its range.
struct K98Pass {
  bool ok = false;
  const char* why = "";
  float sun_color[3] = {}, power = 0.0f, tint[3] = {}, specular[3] = {};
  bool sun_placed = false;
  float sun_place[3] = {};
};
constexpr float kK98LightScale = 1.5f;  // the K98 pixel shader's literal c254.z
K98Pass ReadK98Pass(uint8_t* base, uint32_t node) {
  K98Pass out;
  const PassBinding binding = ReadPassBinding(base, node);
  if (!binding.ok || !binding.values || binding.rows_at != kRowsDetail) {
    out.why = "the pass's binding can't be read, or its rows aren't from c18";
    return out;
  }
  for (uint32_t c = 27; c <= 30; ++c) {
    if (binding.slot[c] != 1) {
      out.why = "c27-c30 aren't all bound to the value block";
      return out;
    }
  }
  if (binding.slot[31] == 1) {
    out.why = "c31 is bound to the value block too";
    return out;
  }
  float power[3] = {};
  // [rexglue-native thread2 helper] 2026-11-25 byname: the registers as the pass's own pixel shader names them, the
  // fixed ones when it doesn't (PassRegistersByName). BDA4BB84's saved table (the work folder's runs/
  // rexglue-native-sweep-f1-island/shots/ngl-side-front1-ps-header.bin, samplers k98_Norm / k98_diffuse / k98_Spec):
  // __1_COD_SHADOW_PROJCOLOR_cmn c27, SpecularPower c28, Diff_tint c29, Spec_tint c30. The tests above, which tell the
  // K98 from the wheels, stay by number; so does the vertex shader's c29 below (its table is another object's, not pass
  // +0xB4).
  const PassRegisterWant want[4] = {
      {"COD_SHADOW_PROJCOLOR", 27}, {"SpecularPower", 28}, {"Diff_tint", 29}, {"Spec_tint", 30}};
  uint32_t at[4];
  PassRegistersByName(base, node, "k98", want, 4, at);
  if (!ReadBound(base, binding, at[0], out.sun_color, 3) || !ReadBound(base, binding, at[1], power, 3) ||
      !ReadBound(base, binding, at[2], out.tint, 3) || !ReadBound(base, binding, at[3], out.specular, 3)) {
    out.why = "a register isn't a number";
    return out;
  }
  if (!FillValue(power[1]) || !FillValue(power[2])) {
    out.why = "c28 isn't a scalar (the wheels' color, not the K98's power)";
    return out;
  }
  out.power = power[0];
  constexpr float kMostColor = 64.0f, kMostScale = 16.0f;
  for (int i = 0; i < 3; ++i) {
    if (FillValue(out.sun_color[i]) || !(out.sun_color[i] >= 0.0f && out.sun_color[i] <= kMostColor) ||
        !(out.tint[i] >= 0.0f && out.tint[i] <= kMostScale) ||
        !(out.specular[i] >= 0.0f && out.specular[i] <= kMostScale)) {
      out.why = "the sun's color, the tint or the specular scale out of its range";
      return out;
    }
  }
  if (!(out.power >= 1.0f && out.power < 1000.0f)) {
    out.why = "the power out of its range";
    return out;
  }
  const PassBinding vertex_binding = ReadVertexBinding(base, node);
  float place[3] = {};
  if (vertex_binding.ok && vertex_binding.slot[29] == 1 && ReadBound(base, vertex_binding, 29, place, 3) &&
      !FillValue(place[0]) && !FillValue(place[1]) && !FillValue(place[2]) && std::isfinite(place[0]) &&
      std::isfinite(place[1]) && std::isfinite(place[2])) {
    out.sun_placed = true;
    std::memcpy(out.sun_place, place, sizeof place);
  }
  out.ok = true;
  return out;
}
// [rexglue-native] 2026-11-10 rn40: glass with an environment cube (The Mace's goggle lenses, "c_papajack_lens_c" with
// Env_Map_Test_Texture "canyon2", a cube). The game draws it with the per-pixel lit models' pixel shader
// FC767C09DBD34C2A (acct2-bro's NOTES, 2026-11-05; its microcode in the work folder's acct2-bro-shaders), blended by
// alpha (rn40: blend 07060706; the opaque draws log 00010001). Its pass binds (rn40's rn25 lines) c16 to the value
// block's +1D0 (x: the cube's bias, 0), c17-c19 the light block's point light, c20-c28 its irradiance rows, c29 +660
// the sun's place (about 2000 units from the object toward the sun), c30 +720 its color (0.905 0.868 0.749 and 0.773
// 0.742 0.640 for two soldiers), c31 +C90 (x: the reflection's scale, 0.6); the highlights' power is its literal c255.w.
// rn40e: the Polish infantry's eyes (material: Reflection_Cube_Map_Texture "canyon2", Normal_Map_Texture
// "c_polinf_head1_n", the head's color map "c_polinf_head1_c"; rn40e-rn40m took them for the helmets, rn40n-rn40p
// found them a thin piece at the front of the face) are the game's pixel shader 5931940F174EA055 (rn40d: host draws
// reading c_polinf_head1_n; microcode in acct2-bro-shaders). It is opaque (blend 00010001), its normal map
// fetched but only its z used (gone in the normalize), so the vertex normal; its pass binds (rn40d's rn25 line) c16
// the eye, c17 +1C0 (x: the cube's bias, 0), c18-c20 the point light, c21-c29 the rows, c30-c33 the sun shadow's
// matrix, c34 +5F0 the sun's place, c35 +6B0 its color, c36 +A60 COD_SHADOW_FARZ (0.001), c37 +B20
// COD_SHADOW_GREYLEVEL (0.4); its literals: highlights of power 500 (c255.y), the cube x 0.072696 (c255.x), the
// highlights and the cube x (0.882, 1, 0.990363) (c254.y, 1, c254.x). The sun is the treads' (B2E0DA00):
// max(mix(its color x the 3 x 3 shadow, 1, saturate(FARZ x the view depth)), GREYLEVEL).
struct LensRegisters {
  const char* shader;
  bool opaque;                  // false: FC767C09's glass, blended by the color map's alpha
  uint32_t rows;                // the rows' first register
  uint32_t bias, place, color;  // registers
  uint32_t reflection;          // its register, 0: kReflection
  uint32_t fade, floor;         // registers, 0: no shadow (FC767C09 reads none)
  float power, reflection_literal, tint[3];
};
constexpr LensRegisters kLensGlass = {"FC767C09DBD34C2A", false, 20, 16, 29, 30, 31, 0, 0, 300.0f, 0.0f, {1, 1, 1}};
constexpr LensRegisters kLensEyes = {"5931940F174EA055", true, 21, 17, 34, 35, 0, 36, 37, 500.0f, 0.072696f,
                                     {0.882f, 1.0f, 0.990363f}};
// (why is set whenever ok is false, for the debug log)
struct LensPass {
  bool ok = false;
  const char* why = "";
  const LensRegisters* registers = nullptr;
  float bias = 0.0f, reflection = 0.0f, fade = 0.0f, floor = 0.0f;
  float sun_place[3] = {}, sun_color[3] = {};
};
LensPass ReadLensPass(uint8_t* base, uint32_t node, const LensRegisters& registers) {
  LensPass out;
  out.registers = &registers;
  const PassBinding binding = ReadPassBinding(base, node);
  if (!binding.ok || !binding.values) {
    out.why = "the pass's binding or values can't be read";
    return out;
  }
  const uint32_t last = registers.floor ? registers.floor : registers.reflection;  // the last from the value block
  if (binding.rows_at != registers.rows || last + 1 >= PassBinding::kMaxRegisters || binding.slot[last + 1] == 1) {
    out.why = "not bound as that shader (its rows' register, or more from the value block after its last)";
    return out;
  }
  out.reflection = registers.reflection_literal;
  if (!ReadBound(base, binding, registers.bias, &out.bias, 1) ||
      !ReadBound(base, binding, registers.place, out.sun_place, 3) ||
      !ReadBound(base, binding, registers.color, out.sun_color, 3) ||
      (registers.reflection && !ReadBound(base, binding, registers.reflection, &out.reflection, 1)) ||
      (registers.fade && (!ReadBound(base, binding, registers.fade, &out.fade, 1) ||
                          !ReadBound(base, binding, registers.floor, &out.floor, 1)))) {
    out.why = "a register isn't bound to the value block, or isn't a number";
    return out;
  }
  constexpr float kMostColor = 64.0f, kMostBias = 4.0f, kMostReflection = 16.0f;
  for (int i = 0; i < 3; ++i) {
    if (FillValue(out.sun_place[i]) || !(out.sun_color[i] >= 0.0f && out.sun_color[i] <= kMostColor)) {
      out.why = "the sun's place is the heap's fill, or its color is out of range";
      return out;
    }
  }
  if (FillValue(out.bias) || !(std::fabs(out.bias) <= kMostBias) ||
      !(out.reflection >= 0.0f && out.reflection <= kMostReflection) || !(out.fade >= 0.0f && out.fade < 1.0f) ||
      !(out.floor >= 0.0f && out.floor <= 1.0f)) {
    out.why = "the cube's bias, the reflection's scale, the fade or the floor is out of its range";
    return out;
  }
  out.ok = true;
  return out;
}
// [acct2-bro] 2026-11-22 SP lane, defect E: the multiplayer scopes' glass (mp_merv's allies kit 4 Springfield and
// axis kit 4 scoped Kar98k: material "lens", effect "standard_12"; the MP lane's x403, its notes DEFECT-E-LENS). The
// game's pixel shader D464FD2ECA69C5E4, over its vertex shader 136BEC0F23AFBC5A (which lights it: the irradiance
// rows, the sun and the nearest point light, and their highlights of power 200, its literal c255.z), reads tf1 the
// level's reflection cube (__17_REFLECTION_CUBEMAP, named by no material), tf2 the color map and tf3 the material's
// reflection_tint map ("bullet_d"), and draws (its 11-54)
//   color = (the color map x c252.x x the light + the tint map x c255.xyz x (the cube x c255.w + the highlights))
//           x c254.zyx,   alpha = c252.x x the color map's alpha,
// the cube along the eye's reflection about the normal plus c16.x ("zero": the value block's +1D0). Its literal block
// holds 4 vectors (c252-c255; x403: (1.519 0.03 0 0) (0 1 1.5 1e-16) (0.4053 0.410837 0.42 1) (0.161504 0.291734
// 0.392 4)): the words that give its shape (c252.zw, c253, c254.w) are checked, its numbers carried (c252.y, the
// cube's blur through its own gradients, has no place natively). ok false (with why) when a step fails.
struct ScopeLensPass {
  bool ok = false;
  const char* why = "";
  float color_scale = 1.0f, out_scale[3] = {1.0f, 1.0f, 1.0f}, tint[3] = {1.0f, 1.0f, 1.0f};
  float reflection = 0.0f, bias = 0.0f;
};
constexpr float kScopeLensPower = 200.0f;  // 136BEC0F's c255.z (x237's saved vertex block: c255 = 0 1 200 0)
ScopeLensPass ReadScopeLensPass(uint8_t* base, const LookSource& look) {
  ScopeLensPass out;
  uint32_t w[32];
  if (!look.Literals(w)) {
    out.why = "its shader's numbers not read";
    return out;
  }
  if (w[2] != 0 || w[3] != 0 || w[4] != 0 || w[5] != 0x3F800000u || w[6] != 0x3FC00000u || w[7] != 0x24E69595u ||
      w[11] != 0x3F800000u) {
    out.why = "not the shape of D464FD2E's numbers";
    return out;
  }
  float v[16];  // c252 .. c255
  std::memcpy(v, w, sizeof v);
  const auto in = [](float x, float low, float high) { return x > low && x <= high; };
  if (!in(v[0], 0.0f, 8.0f) || !in(v[8], 0.0f, 4.0f) || !in(v[9], 0.0f, 4.0f) || !in(v[10], 0.0f, 4.0f) ||
      !in(v[12], 0.0f, 4.0f) || !in(v[13], 0.0f, 4.0f) || !in(v[14], 0.0f, 4.0f) || !in(v[15], 0.0f, 16.0f)) {
    out.why = "its numbers out of range";
    return out;
  }
  out.color_scale = v[0];
  out.out_scale[0] = v[10];  // the red's c254.z (54: oC0.rgb = r0.zxy x c254.zyx)
  out.out_scale[1] = v[9];
  out.out_scale[2] = v[8];
  std::memcpy(out.tint, v + 12, sizeof out.tint);
  out.reflection = v[15];
  const PassBinding binding = look.Binding();  // c16: 0 where it isn't bound from the value block
  float bias = 0.0f;
  if (binding.ok && binding.values && ReadBound(base, binding, 16, &bias, 1) && !FillValue(bias) &&
      std::fabs(bias) <= 4.0f) {
    out.bias = bias;
  }
  out.ok = true;
  return out;
}
// [acct2-bro] 2026-11-22 defect E: the texture of a material's sampler named *reflection_tint* (the scopes'
// "bullet_d"), 0 when none (as MetalMaskSampler)
uint32_t ReflectionTintSampler(uint8_t* base, uint32_t material) {
  return TextureList(base, material).Named(base, "reflection_tint");
}
// [rexglue-native] 2026-11-10 rn40t: the Polish infantry's helmets (the color map "c_polinf_head1_c" with its normal
// map and a specular map, drawn as their own object at the soldier's place; rn40r's flat-white check) are the game's
// pixel shader 1D4725CEF0551EBB (vertex shader 85DA0D7EC65AC77C; rn40d's host draws). rn40n/rn40p: 5931940F174EA055
// (kLensEyes above) draws the eyes, not the helmets. Before rn40t they were drawn as other bumped models, with the
// light set's sun (0.373 0.358 0.309: the scene's / 2.4 x the light grid's share) where the game's is the pass's
// PROJCOLOR (0.905 0.868 0.749), and no shadow floor or fade: darker than the game's.
// Its pass binds (rn40s's rn25 line) c16 the eye's place (slot 2 +270), c17 / c18 the nearest point light's place and
// color (the light block's +40 / +30), c19-c27 the rows (its +F0), then from the value block c28 position_Light0
// (+5D0), c29 PROJCOLOR (+690), c30 COD_SHADOW_FARZ (+A40), c31 COD_SHADOW_GREYLEVEL (+B00): the soldiers' uniforms'
// registers (21168F53, kSunRegisters) at the skin's offsets. From its microcode (work folder acct2-bro-shaders) and its
// literals at its draws (rn40d: c253 (13.662 2.38486 3 0), c254 (-1 1 0.5 2), c255 (13.662 1.737 0 1)):
//   - the normal map's (2A - 1, 2G - 1, sqrt(|1 - x^2 - y^2|)), unscaled, on the frame from the screen slopes
//     (instructions 10-22, 31-71);
//   - the base x mix(1.737, 1, s), s = t^2 (3 - 2t), t = saturate(N.V) (76, 78, 81-82, 85, 88-89): the skin's form
//     (3949D29E's 1.215);
//   - the sun = max(mix(PROJCOLOR x the 3 x 3 shadow, 1, saturate(FARZ x the view depth)), GREYLEVEL), its way from
//     position_Light0 (62-64, 73, 83, 92, 103-108);
//   - the light = the nine rows + saturate(N.L) x the sun + saturate(N.L') x the point light's color x its falloff
//     (72, 75-98, 110-111);
//   - the highlights = (the sun x saturate(N.H)^13.662 + the point light's x saturate(N.H')^13.662) x 2.38486 x the
//     specular map, no N.L (105, 108-109, 112-115);
//   - out = the light x the base + the highlights (116).
// That is the skin's (ngl_vk.h noise_swatch) with no noise swatch, so the helmets are drawn as the skin with these
// numbers and the swatch's share 0. Told apart by the pass's binding (HelmetLayout): rows from c19, c16 the eye, c17 and
// c18 the point light, c28-c31 from the value block and nothing from it at c32 (the gun metal, CFC45995D1294CCE, also
// has its rows from c19 but binds c32). ok when all four are read and in their ranges.
constexpr uint32_t kRowsHelmet = 19;
constexpr uint32_t kHelmetEye = 16, kHelmetPointPlace = 17, kHelmetPointColor = 18;
constexpr uint32_t kHelmetPlace = 28, kHelmetColor = 29, kHelmetFade = 30, kHelmetFloor = 31;
constexpr float kHelmetEdgeLift = 1.737f;           // c255.y
constexpr float kHelmetSpecularPower = 13.662f;     // c253.x (and c255.x)
constexpr float kHelmetSpecularScale = 2.38486f;    // c253.y
// [rexglue-native] 2026-11-10 rn40x: ADC02DCE4FDC9253 binds the same registers (rn40v took papajack's and bangboom's
// bodies, c_*_m_body_c, as helmets), and the near Polish infantry soldier's helmet (material ADEA4440) is drawn by it
// too, not by 1D4725CE: rn40w listed the materials' samplers, which are the shaders' tf2 on in order. 1D4725CE's hold
// Normal_Map, Diffuse_Map, Specular_Map (its tf2 normal, tf3 color, tf4 specular); ADC02DCE's hold Normal_Map,
// Normal_Swatch, Diffuse_Map, Noise_Swatch, Specular_Map (its tf2-tf6). From ADC02DCE's microcode (acct2-bro-shaders)
// and literals (rn40d: c252 (1.737 28.717 3.641 0), c253 (23.783 13.662 2 3), c254 (-1 1 0.5 -0.5), c255 (0.655
// 13.662 0 1)), it is 1D4725CE's with:
//   - the Normal_Swatch at (uv - 0.5) x 28.717 + 0.5 folded into the normal map whole (instructions 11-29: the
//     uniforms' fold with the mask at 1, both z's as sqrt(|1 - x^2 - y^2|));
//   - the highlights' mask mix(3.641 x the specular map, the Noise_Swatch at (uv - 0.5) x 23.783 + 0.5, 1 - 0.655)
//     (60-62, 75, 77, 122, 125) in place of 2.38486 x the specular map. The base x mix(1.737, 1, s), the sun, the
//     light and the highlights' power 13.662 are the same.
constexpr float kWovenSwatchRepeat = 28.717f;       // c252.y
constexpr float kWovenSpecularScale = 3.641f;       // c252.z
constexpr float kWovenNoiseRepeat = 23.783f;        // c253.x
constexpr float kWovenNoiseMix = 1.0f - 0.655f;     // 1 - c255.x
bool HelmetLayout(const PassBinding& binding) {
  if (binding.rows_at != kRowsHelmet || binding.slot[kHelmetEye] != 2 || binding.slot[kHelmetPointPlace] != 4 ||
      binding.offset[kHelmetPointPlace] != 0x40 || binding.slot[kHelmetPointColor] != 4 ||
      binding.offset[kHelmetPointColor] != 0x30 || binding.slot[kHelmetFloor + 1] == 1) {
    return false;
  }
  for (uint32_t c = kHelmetPlace; c <= kHelmetFloor; ++c) {
    if (binding.slot[c] != 1) return false;
  }
  return true;
}
// (why is set whenever ok is false, for the debug log)
struct HelmetPass {
  bool ok = false;
  const char* why = "";
  bool sun_placed = false;  // a twin without shadows may not name the place: the sun's way is then the scene's
  float sun_place[3] = {}, sun_color[3] = {};
  float shadow_fade = 0.0f, shadow_floor = 0.0f;
};
HelmetPass ReadHelmetPass(const LookSource& look) {
  HelmetPass out;
  const PassBinding binding = look.Binding();
  if (!binding.ok || !binding.values) {
    out.why = "the pass's binding or values can't be read";
    return out;
  }
  if (!HelmetLayout(binding)) {
    out.why = "not bound as 1D4725CEF0551EBB";
    return out;
  }
  out.sun_placed = look.SunPlace(binding, kHelmetPlace, out.sun_place);
  if ((!out.sun_placed && !look.ForTwin()) || !look.SunColor(binding, kHelmetColor, out.sun_color) ||
      !look.ShadowNumber(binding, kHelmetFade, &out.shadow_fade) ||
      !look.ShadowNumber(binding, kHelmetFloor, &out.shadow_floor)) {
    out.why = "a register isn't bound to the value block, or isn't a number";
    return out;
  }
  constexpr float kMostColor = 64.0f;
  for (int i = 0; i < 3; ++i) {
    if (FillValue(out.sun_place[i]) || !(out.sun_color[i] >= 0.0f && out.sun_color[i] <= kMostColor)) {
      out.why = "the sun's place is the heap's fill, or its color is out of range";
      return out;
    }
  }
  if (!(out.shadow_fade >= 0.0f && out.shadow_fade < 1.0f) ||
      !(out.shadow_floor >= 0.0f && out.shadow_floor <= 1.0f)) {
    out.why = "the fade or the floor is out of its range";
    return out;
  }
  out.ok = true;
  return out;
}
// [rexglue-native] 2026-11-10 rn40y: the Polish infantry's heads drawn without a specular map (materials ADEA4F20 and
// ADEA12C0, on the soldiers away from the camera; rn40s-rn40x's watched generic bumped draws) are the game's pixel
// shader 2340DF59702A9AD4 (vertex shader FE02FFA1, skinned). Its pass binds (rn40s's rn25 line) c16 the nearest point
// light's color (the light block's +30), c17-c25 the rows (+F0), then from the value block c26 PROJCOLOR (+6B0), c27
// COD_SHADOW_FARZ (+A60), c28 COD_SHADOW_GREYLEVEL (+B20), and c29-c31 from slot 6 (the shadow map's); the sun's way
// is its vertex shader's (o5: c168 - the position), not bound here, so the native draw keeps the light's own way. From
// its microcode (work folder acct2-bro-shaders) and literals (rn40d: c254 (2 0.2 3 5), c255 (0.5 -1 0 1)):
//   - the normal map's G and A, unscaled, z = sqrt(|1 - x^2 - y^2|), on the frame from the screen slopes (instructions
//     9-16, 21-24, 39-78);
//   - the sun = max(mix(PROJCOLOR x the 3 x 3 shadow, 1, saturate(FARZ x the view depth)), GREYLEVEL) (89-90, 93-94,
//     97), times saturate(N.L) and a soft terminator s = t^2 (3 - 2t), t = saturate(5 x (the vertex normal . L + 0.2))
//     (45-60, 98, 100); the point light the same, with its own way and falloff (76-83, 101);
//   - out = (the nine rows + those) x the color map (102): no highlights, no edge lift.
// Drawn as the skin with every extra off (edge lift 1, no highlights, no noise) and ngl_vk.h's skin_terminator.
constexpr uint32_t kRowsPlainHead = 17;
constexpr uint32_t kPlainHeadPointColor = 16, kPlainHeadColor = 26, kPlainHeadFade = 27, kPlainHeadFloor = 28;
constexpr float kPlainHeadTerminatorBias = 0.2f;    // c254.y
constexpr float kPlainHeadTerminatorScale = 5.0f;   // c254.w
struct PlainHeadPass {
  bool ok = false;
  const char* why = "";
  float sun_color[3] = {};
  float shadow_fade = 0.0f, shadow_floor = 0.0f;
};
PlainHeadPass ReadPlainHeadPass(const LookSource& look) {
  PlainHeadPass out;
  const PassBinding binding = look.Binding();
  if (!binding.ok || !binding.values) {
    out.why = "the pass's binding or values can't be read";
    return out;
  }
  if (binding.rows_at != kRowsPlainHead || binding.slot[kPlainHeadPointColor] != 4 ||
      binding.offset[kPlainHeadPointColor] != 0x30 || binding.slot[kPlainHeadColor] != 1 ||
      binding.slot[kPlainHeadFade] != 1 || binding.slot[kPlainHeadFloor] != 1 ||
      binding.slot[kPlainHeadFloor + 1] == 1) {
    out.why = "not bound as 2340DF59702A9AD4";
    return out;
  }
  if (!look.SunColor(binding, kPlainHeadColor, out.sun_color) ||
      !look.ShadowNumber(binding, kPlainHeadFade, &out.shadow_fade) ||
      !look.ShadowNumber(binding, kPlainHeadFloor, &out.shadow_floor)) {
    out.why = "a register isn't bound to the value block, or isn't a number";
    return out;
  }
  constexpr float kMostColor = 64.0f;
  for (int i = 0; i < 3; ++i) {
    if (!(out.sun_color[i] >= 0.0f && out.sun_color[i] <= kMostColor)) {
      out.why = "the sun's color is out of range";
      return out;
    }
  }
  if (!(out.shadow_fade >= 0.0f && out.shadow_fade < 1.0f) ||
      !(out.shadow_floor >= 0.0f && out.shadow_floor <= 1.0f)) {
    out.why = "the fade or the floor is out of its range";
    return out;
  }
  out.ok = true;
  return out;
}
// [acct2-bro] 2026-11-12 rn60a: a soldier's simpler body. The game has two models of a soldier: the detailed one
// (Huxley's: six surfaces; uniform, head, eyes) and one of three surfaces that it draws from some way off, and for
// single frames at a hitch (rn59a to rn59c: the same pose, the same place, in time). The simpler one's uniform is the
// game's pixel shader D2B5785887F9C326 (vertex shader B84134EC5DB5D857, skinned; 3 to 4 of a hundred triangles in
// Chambois and on the island). Its listing (the falaise dump; read into results/acct2-bro-1112/gp/sd1.txt) in short:
//   - the normal map's alpha and green, z = sqrt(|1 - x^2 - y^2|), on a frame made from the screen slopes of the place
//     and of the texture coordinates (its corners carry no frame; instructions 9-27, 39-84);
//   - the sun = max(mix(PROJCOLOR x the 3 x 3 shadow, 1, saturate(FARZ x the view depth)), GREYLEVEL) x saturate(N.L),
//     L from position_Light0 to the place (c28 to c31: the registers the uniforms' 21168F53BCF9D156 reads them from);
//   - the light block's point light: c18 x saturate(1 - its distance x c17.x) x saturate(N.L), c16 its place;
//   - the nine rows (c19-c27), and out = (the rows + the sun + the point light) x the color map x c255.xyz, a color
//     compiled into the shader (1.11383 1.115 1.04475): no highlights, no sheen, no fabric mask.
// The native side drew it as a generic bumped surface: the sun x the shadow with no floor (nothing of the sun in shade,
// where the game keeps GREYLEVEL of it), the light block's way to the sun, no tint. So it was darker and flatter than
// the detailed model, and a soldier flashed when the game swapped the two for a frame (the owner, 11-10 and 11-12).
// Now drawn as the skin with every extra off (as the plain heads, without their terminator), the sun as the pass
// binds it, and ngl_vk.h's skin_tint.
// Told by its binding: the rows at c19 as the uniforms', but c16, c17, c18 the light block's +40, +50, +30 (the
// uniforms' c16 is the eye), c28-c31 from the value block and c32 not; and by its own numbers: a block of four
// vectors, two of zeros, then c254 (0.5 -1 0 1) and c255 (the tint, 0.5).
// [acct2-bro] 2026-11-12 rn60b: the same body has a second shader, DCC2532F5D60F420 (vertex shader 1CDCA07E4D646752;
// m28a's "rn60a not a plain body" lines: a quarter of Saint-Lo's simpler bodies, the same materials on other
// soldiers): the same normal, rows, point light and tint, and the sun = PROJCOLOR x saturate(N.L) with no shadow map,
// no floor and no fade (its listing: results/acct2-bro-1112/gp/sd2.txt). Its pass binds c28 and c29 from the value
// block (position_Light0 and PROJCOLOR, at that state's own offsets) and c30, c31 from the shadow map's slot, which
// the shader doesn't read; its own numbers are c254 (0 1 . .) and c255 (the tint, -1).
constexpr uint32_t kRowsPlainBody = 19;  // as kRowsSoldierFabric and kRowsMetal
constexpr uint32_t kPlainBodyPointPlace = 16, kPlainBodyPointRange = 17, kPlainBodyPointColor = 18;
constexpr uint32_t kPlainBodySunPlace = 28, kPlainBodySunColor = 29, kPlainBodyFade = 30, kPlainBodyFloor = 31;
struct PlainBodyPass {
  bool ok = false;
  bool shadowed = true;  // rn60b: D2B5785887F9C326; false: DCC2532F5D60F420 (no shadow map, floor or fade)
  const char* why = "";
  float tint[3] = {1.0f, 1.0f, 1.0f};  // c255.xyz
  float sun_color[3] = {}, sun_place[3] = {};
  float shadow_fade = 0.0f, shadow_floor = 0.0f;
};
PlainBodyPass ReadPlainBodyPass(uint8_t* base, uint32_t node) {
  PlainBodyPass out;
  const PassBinding binding = ReadPassBinding(base, node);
  if (!binding.ok || !binding.values) {
    out.why = "the pass's binding or values can't be read";
    return out;
  }
  const auto light_block = [&binding](uint32_t constant, uint32_t offset) {
    return binding.slot[constant] == 4 && binding.offset[constant] == offset;
  };
  const bool bound = binding.rows_at == kRowsPlainBody && light_block(kPlainBodyPointPlace, 0x40) &&
                     light_block(kPlainBodyPointRange, 0x50) && light_block(kPlainBodyPointColor, 0x30) &&
                     binding.slot[kPlainBodySunPlace] == 1 && binding.slot[kPlainBodySunColor] == 1;
  const bool with_shadow = binding.slot[kPlainBodyFade] == 1 && binding.slot[kPlainBodyFloor] == 1 &&
                           binding.slot[kPlainBodyFloor + 1] != 1;
  const bool without_shadow = binding.slot[kPlainBodyFade] != 1;  // rn60b
  if (!bound || (!with_shadow && !without_shadow)) {
    out.why = "not bound as D2B5785887F9C326 or DCC2532F5D60F420";
    return out;
  }
  uint32_t w[32];
  if (!PassPixelLiterals(base, node, w)) {
    out.why = "its pixel shader's own numbers can't be read";
    return out;
  }
  // The shader's last two vectors, c254 and c255: at words 8 to 15 of a block of four vectors (two of zeros in
  // front), else at words 24 to 31 of a block of eight. D2B5785887F9C326: c254 = (0.5, -1, 0, 1), c255.w = 0.5;
  // DCC2532F5D60F420: c254 = (0, 1, ., .), c255.w = -1.
  const auto shaped = [&w, with_shadow](uint32_t at) {
    return with_shadow ? w[at] == 0x3F000000u && w[at + 1] == 0xBF800000u && w[at + 2] == 0 &&
                             w[at + 3] == 0x3F800000u && w[at + 7] == 0x3F000000u
                       : w[at] == 0 && w[at + 1] == 0x3F800000u && w[at + 7] == 0xBF800000u;
  };
  bool front_zero = true;
  for (int i = 0; i < 8; ++i) front_zero = front_zero && w[i] == 0;
  const uint32_t at = front_zero && shaped(8) ? 8 : shaped(24) ? 24 : 0;
  if (!at) {
    out.why = with_shadow ? "its pixel shader's own numbers are not D2B5785887F9C326's"
                          : "its pixel shader's own numbers are not DCC2532F5D60F420's";
    return out;
  }
  out.shadowed = with_shadow;
  std::memcpy(out.tint, &w[at + 4], sizeof out.tint);
  if (!ReadBound(base, binding, kPlainBodySunColor, out.sun_color, 3) ||
      !ReadBound(base, binding, kPlainBodySunPlace, out.sun_place, 3) ||
      (with_shadow && (!ReadBound(base, binding, kPlainBodyFade, &out.shadow_fade, 1) ||
                       !ReadBound(base, binding, kPlainBodyFloor, &out.shadow_floor, 1)))) {
    out.why = "a register isn't bound to the value block, or isn't a number";
    return out;
  }
  constexpr float kMostColor = 64.0f;
  for (int i = 0; i < 3; ++i) {
    if (!(out.sun_color[i] >= 0.0f && out.sun_color[i] <= kMostColor)) {
      out.why = "the sun's color is out of range";
      return out;
    }
    if (!(out.tint[i] >= 0.25f && out.tint[i] <= 4.0f)) {
      out.why = "the tint is out of range";
      return out;
    }
  }
  if (!(out.shadow_fade >= 0.0f && out.shadow_fade < 1.0f) ||
      !(out.shadow_floor >= 0.0f && out.shadow_floor <= 1.0f)) {
    out.why = "the fade or the floor is out of its range";
    return out;
  }
  out.ok = true;
  return out;
}
constexpr uint32_t kParameterValue = 0x14;

// ParameterName, or the name one pointer deep (side29: the parameter entries' own words hold no string; their first
// two words point into the effect).
// The printable text right at `at` (a descriptor is {hash, name in place}), "" when it isn't 3 or more characters.
std::string InlineName(uint8_t* base, uint32_t at) {
  if (!Readable(at)) return "";
  std::string name;
  const uint8_t* text = DataPointer(base, at);  // side164: as GpuU32 ([rexglue-native-mem] DataPointer)
  for (uint32_t k = 0; k < 40; ++k) {
    const uint8_t c = text[k];
    if (c == 0) break;
    if (c < 0x20 || c > 0x7E) return "";
    name += static_cast<char>(c);
  }
  return name.size() >= 3 ? name : "";
}

std::string DeepName(uint8_t* base, uint32_t at) {
  std::string name = ParameterName(base, at);
  if (name != "-") return name;
  if (!(name = InlineName(base, at + 4)).empty()) return "\"" + name + "\" in place";
  for (uint32_t k = 0; k < 0x10; k += 4) {
    const uint32_t inner = g::ReadU32(base, at + k);
    if (!Pointer(inner) || !Readable(inner) || Moved(inner)) continue;  // [rexglue-native-mem] never moved
    name = ParameterName(base, inner);
    if (name != "-") return "+" + std::to_string(k) + " -> " + name;
    if (!(name = InlineName(base, inner + 4)).empty())
      return "+" + std::to_string(k) + " -> \"" + name + "\" in place";
  }
  return "-";
}

void ShowShaderState(uint8_t* base, uint32_t state) {
  static std::unordered_set<uint32_t> shown;
  if (!Pointer(state) || !Readable(state) || shown.count(state) || shown.size() >= 12) return;
  shown.insert(state);
  REXLOG_INFO("cod3: ngl side: state {:08X}: {} / {}", state, Words(base, state, 8), Words(base, state + 0x20, 8));
  for (uint32_t at : {0x20u, 0x24u}) {  // the effect's objects
    const uint32_t effect = g::ReadU32(base, state + at);
    if (Pointer(effect) && Readable(effect))
      REXLOG_INFO("cod3: ngl side: state {:08X} +{:02X} effect {:08X}: {} / {}", state, at, effect,
                  Words(base, effect, 8), Words(base, effect + 0x20, 8));
  }
  uint32_t parameter = g::ReadU32(base, state + kStateParameters);
  for (int k = 0; k < 24 && Pointer(parameter) && Readable(parameter); ++k) {
    const uint32_t code = g::ReadU32(base, parameter + kParameterCode);
    const uint32_t value = g::ReadU32(base, parameter + kParameterValue);
    std::string floats = "-";
    if (Pointer(value) && Readable(value) && Readable(value + 12)) {
      char text[128];
      std::snprintf(text, sizeof text, "(%g %g %g %g)", g::ReadF32(base, value), g::ReadF32(base, value + 4),
                    g::ReadF32(base, value + 8), g::ReadF32(base, value + 12));
      floats = text;
    }
    const uint32_t described = g::ReadU32(base, parameter);
    REXLOG_INFO("cod3: ngl side: state {:08X} parameter {}: code {:02X}, value at {:08X} {}, name {}, words {}; "
                "described at {:08X}: {}",
                state, k, code, value, floats, DeepName(base, parameter), Words(base, parameter, 8), described,
                Pointer(described) && Readable(described) ? Words(base, described, 8) : std::string("-"));
    parameter = g::ReadU32(base, parameter + kParameterNext);
  }
}

// Any shader state's parameters named like fog (FogColor is on some effects, side29), each name once, to find the
// haze's color and distances: "fog parameter N on state S: code C, value (a b c d)".
void HuntFog(uint8_t* base, uint32_t state) {
  static std::unordered_set<std::string> shown;
  static std::unordered_set<uint32_t> states;
  if (shown.size() >= 12 || states.size() >= 4096 || !Pointer(state) || !Readable(state) ||
      !states.insert(state).second)
    return;
  uint32_t parameter = g::ReadU32(base, state + kStateParameters);
  for (int k = 0; k < 64 && Pointer(parameter) && Readable(parameter); ++k) {
    const std::string name = DeepName(base, parameter);
    std::string lower;
    for (char c : name) lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (lower.find("fog") != std::string::npos && shown.insert(name).second) {
      const uint32_t value = g::ReadU32(base, parameter + kParameterValue);
      std::string floats = "-";
      if (Pointer(value) && Readable(value) && Readable(value + 12)) {
        char text[128];
        std::snprintf(text, sizeof text, "(%g %g %g %g)", g::ReadF32(base, value), g::ReadF32(base, value + 4),
                      g::ReadF32(base, value + 8), g::ReadF32(base, value + 12));
        floats = text;
      }
      REXLOG_INFO("cod3: ngl side: fog parameter {} on state {:08X}: code {:02X}, value at {:08X} {}", name, state,
                  g::ReadU32(base, parameter + kParameterCode), value, floats);
    }
    parameter = g::ReadU32(base, parameter + kParameterNext);
  }
}

// side181: the world's two nearby lights. The lightmapped world's pixel shaders take LIGHT_POSITION1/2, LIGHT_COLOR1/2
// and the vertex shaders LIGHT_INVFAR1/2 (side165's names); a shader state's parameters named like a light, each name
// with its first 3 values, to find where the game keeps them: "light parameter N on state S: code C, value (a b c d)".
void HuntLights(uint8_t* base, uint32_t state) {
  static std::unordered_map<std::string, int> shown;
  static std::unordered_set<uint32_t> states;
  if (shown.size() >= 24 || states.size() >= 4096 || !Pointer(state) || !Readable(state) ||
      !states.insert(state).second)
    return;
  uint32_t parameter = g::ReadU32(base, state + kStateParameters);
  for (int k = 0; k < 64 && Pointer(parameter) && Readable(parameter); ++k) {
    const std::string name = DeepName(base, parameter);
    std::string lower;
    for (char c : name) lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (lower.find("light") != std::string::npos && shown[name]++ < 3) {
      const uint32_t value = g::ReadU32(base, parameter + kParameterValue);
      std::string floats = "-";
      if (Pointer(value) && Readable(value) && Readable(value + 12)) {
        char text[128];
        std::snprintf(text, sizeof text, "(%g %g %g %g)", g::ReadF32(base, value), g::ReadF32(base, value + 4),
                      g::ReadF32(base, value + 8), g::ReadF32(base, value + 12));
        floats = text;
      }
      REXLOG_INFO("cod3: ngl side: light parameter {} on state {:08X}: code {:02X}, value at {:08X} {}", name, state,
                  g::ReadU32(base, parameter + kParameterCode), value, floats);
    }
    parameter = g::ReadU32(base, parameter + kParameterNext);
  }
}

// The sun as the game's shaders get it, from a shader state's parameter list (side29-30, COD3-NGL-MAP.md):
// position_light0 / cod_shadow_position (code 0x35: the sun's position, its direction times 10^6; a point light's is
// a plain position, left out here), cod_shadow_projcolor (0x37: its color) and __40_temp1_cmn (0x2A: 0.39 gray in the
// forest), taken as the ambient when the list has it.
constexpr uint32_t kCodeLightPosition = 0x35;
constexpr uint32_t kCodeLightColor = 0x37;
constexpr uint32_t kCodeAmbient = 0x2A;
constexpr float kSunFarAway = 1e5f;      // longer than this: a direction, not a place
constexpr float kDefaultAmbient = 0.35f;
// [rexglue-native] 2026-11-09 rn18: a parameter value still holding the fill 0xCDCDCDCD was never written. The Mace's
// states (a storm, no sun) have their sun position and color there: read as floats, -4.3e8 each, so the sun "traveled"
// 0.577 0.577 0.577 with a color of -4.3e8, and with cod3_debug_ngl_side_model_light 2 every soldier's and vehicle's
// first light became that (rn16d, rn17b: the soldiers far darker than the game's). Such a value, or a sun color outside
// 0..kSunColorMost, is no sun.
constexpr uint32_t kUnwrittenFill = 0xCDCDCDCD;
constexpr float kSunColorMost = 64.0f;

struct Sun {
  bool ok = false;
  float direction[3] = {0, 0, -1};  // the way the light travels
  float color[3] = {1, 1, 1};
  float ambient[3] = {kDefaultAmbient, kDefaultAmbient, kDefaultAmbient};
  // side99: up to three more directional lights (a light set's next strongest), as the game's vertex shaders light by
  // four (shader_C4130C72D4721102: c4-c7 the directions, c8-c10 their colors, c11 the ambient, saturated)
  uint32_t more = 0;
  float more_direction[3][3] = {};
  float more_color[3][3] = {};
};
Sun g_sun;  // the last one a state had, for draws whose own state has none
// [acct2-bro] 2026-11-12 rn57k (cod3_debug_ngl_side_common_sun; see the setting): the sun most nodes of the frame
// before had, for the draws whose own node has none. Counted as SolidDraws reads each node's (the front scene's
// left out: the gun has its own light), picked at the frame's end.
Sun g_common_sun;
uint64_t g_common_sun_key = 0;
struct SunCount {
  uint32_t count = 0;
  Sun sun;  // the first one counted under its key
};
std::unordered_map<uint64_t, SunCount> g_sun_counts;  // this frame's so far, by SunKey

// One key for the suns alike to a thousandth in their way, color and ambient
uint64_t SunKey(const Sun& sun) {
  uint64_t key = 1469598103934665603ull;  // FNV-1a over the nine values
  auto mix = [&key](float value) {
    const int64_t thousandths = std::isfinite(value) ? std::llround(double{value} * 1000.0) : 0;
    key = (key ^ static_cast<uint64_t>(thousandths)) * 1099511628211ull;
  };
  for (float value : sun.direction) mix(value);
  for (float value : sun.color) mix(value);
  for (float value : sun.ambient) mix(value);
  return key;
}

void CountSun(const Sun& sun, std::unordered_map<uint64_t, SunCount>& counts) {
  SunCount& one = counts[SunKey(sun)];
  if (one.count++ == 0) one.sun = sun;
}

// At the end of a frame's draws: the sun most of its nodes had becomes the common one. The one kept stays while it
// is still among the frame's and not outnumbered two to one, so two near-even ones don't take turns; a frame
// without any sun keeps the last.
void PickCommonSun() {
  const SunCount* most = nullptr;
  uint64_t most_key = 0;
  for (const auto& [key, one] : g_sun_counts) {
    if (!most || one.count > most->count || (one.count == most->count && key < most_key)) {
      most = &one;
      most_key = key;
    }
  }
  if (most) {
    const auto kept = g_common_sun.ok ? g_sun_counts.find(g_common_sun_key) : g_sun_counts.end();
    if (kept == g_sun_counts.end() || kept->second.count * 2 < most->count) {
      g_common_sun = most->sun;
      g_common_sun_key = most_key;
    }
  }
  g_sun_counts.clear();
}
// side108: the way the sun travels, from the last light set with a directional light (a soldier's: the sun the light
// grid weights), for the native sun's shadow
float g_sun_way[3] = {0, 0, -1};
bool g_sun_way_known = false;

}  // namespace
}  // namespace cod3::ngl_side
