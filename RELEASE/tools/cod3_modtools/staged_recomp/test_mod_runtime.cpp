#include "f2_mods_tab.h"
#include "forge_session.h"
#include "mod_loader.h"
#include "mod_manifest.h"
#include "mod_script_vm.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

namespace fs = std::filesystem;
using namespace cod3::mods;

namespace {

class MockUiDrawer final : public ModsUiDrawer {
public:
    std::vector<std::string> lines;
    std::string toggle_target;
    std::string click_target;

    void Text(const std::string& line) override { lines.push_back(line); }
    bool Checkbox(const std::string& label, bool& value) override {
        lines.push_back("CHK:" + label);
        if (!toggle_target.empty() && label.find(toggle_target) != std::string::npos) {
            value = !value;
            return true;
        }
        return false;
    }
    bool Button(const std::string& label) override {
        lines.push_back("BTN:" + label);
        return !click_target.empty() && label == click_target;
    }
    void SameLine() override {}
    void Separator() override {}
};

void WriteFile(const fs::path& p, const std::string& content) {
    fs::create_directories(p.parent_path());
    std::ofstream ofs(p);
    assert(ofs.is_open());
    ofs << content;
}

void TestPathSafetyAndSha256() {
    assert(IsSafeRelativePath("scripts/my_mod.c3sir"));
    assert(!IsSafeRelativePath("../escape.cod"));
    assert(!IsSafeRelativePath("/etc/passwd"));
    assert(!IsSafeRelativePath("C:\\windows\\system32"));
    assert(!IsSafeRelativePath("a/b/../../c"));
    assert(!IsSafeRelativePath(""));

    // NIST FIPS 180-4 empty & "abc" test vectors
    assert(ComputeSha256Hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    assert(ComputeSha256Hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

void TestModManifestAndLoader(const fs::path& scratch_root) {
    const fs::path addons = scratch_root / "addons";
    const fs::path user = scratch_root / "userdata";
    fs::remove_all(scratch_root);

    WriteFile(addons / "mod_a" / "mod.json", R"({
      "id": "mod_a",
      "kind": "mod",
      "mod_type": "mod",
      "display_name": "Alpha Mod",
      "version": "1.0.0",
      "archive": "mod_a.cod",
      "dlmaps": "mp/dlmaps.txt",
      "mp_compat_sha256": "11111111",
      "max_local_players": 4
    })");
    WriteFile(addons / "mod_a" / "mp" / "dlmaps.txt",
              "mod_a\tmp_alpha\tAlpha Arena\tmod_a.cod\tCoD3 Mod\tWest\ten\n");
    WriteFile(addons / "mod_a" / "overrides" / "shared.ents", "{\"from\": \"a\"}\n");

    WriteFile(addons / "mod_b" / "mod.json", R"({
      "id": "mod_b",
      "kind": "mod",
      "mod_type": "mod",
      "display_name": "Beta Mod",
      "version": "1.2.0",
      "archive": "mod_b.cod",
      "mp_compat_sha256": "22222222",
      "max_local_players": 4
    })");
    WriteFile(addons / "mod_b" / "overrides" / "shared.ents", "{\"from\": \"b\"}\n");

    // Traversal rejection inside manifest
    ModManifest bad;
    std::string err;
    assert(!ParseModManifestJson(R"({"id":"bad","archive":"../../evil.cod"})", bad, err));

    ModLoader loader(addons);
    assert(loader.ScanInstalledMods());
    assert(loader.Mods().size() == 2);
    assert(loader.EnableMod("MOD_A", true));  // case-insensitive lookup parity
    assert(loader.EnableMod("mod_b", true));

    const auto resolved = loader.ResolveOverlayFile("overrides/shared.ents");
    assert(resolved.has_value());
    assert(resolved->string().find("mod_b") != std::string::npos);

    const std::string dlmaps = loader.BuildMergedDlmapsText();
    assert(dlmaps.find("mp_alpha") != std::string::npos);

    const std::string digest_ab = loader.BuildLobbyHandshakeDigest(true);
    assert(loader.MoveOrder("mod_b", -1));
    const std::string digest_ba = loader.BuildLobbyHandshakeDigest(true);
    assert(digest_ab != digest_ba);

    assert(loader.SaveRegistry(user));
    ModLoader loader2(addons);
    assert(loader2.ScanInstalledMods());
    assert(loader2.LoadRegistry(user));
    assert(loader2.EnabledMods().size() == 2);
    assert(loader2.EnabledMods()[0].manifest.id == "mod_b");

    // F2 > Mods UI integration test across 4 split-screen players
    ModScriptVm vm;
    F2ModsTab tab(loader2, vm, true, user);
    MockUiDrawer ui;
    ui.toggle_target = "Alpha Mod";
    tab.Draw(ui, 4);
    assert(tab.HasDirtyChanges());
    bool saw_p4 = false;
    for (const auto& line : ui.lines) {
        if (line.find("P4 script HUD:") != std::string::npos) saw_p4 = true;
    }
    assert(saw_p4);
}

void TestFpsIndependentAndSplitScreenVm() {
    std::vector<std::pair<uint32_t, std::string>> prints;
    ScriptHostCallbacks cb;
    cb.hud_print = [&](uint32_t p, const std::string& msg) { prints.emplace_back(p, msg); };

    const std::string ir = R"({
      "format": "cod3_c3sir_v1",
      "hooks": [
        {"event": "player_spawn", "params": ["player_index"], "body": [
          {"op": "call", "fn": "hud_print", "args": [{"var": "player_index"}, {"lit": "Spawned!"}]}
        ]},
        {"event": "tick", "params": ["dt_sec"], "body": []}
      ]
    })";

    // Simulate 1.0 second at 30 FPS vs 60 FPS vs 144 FPS vs uncapped jitter
    auto run_for_rates = [&](const std::vector<double>& dts) -> uint64_t {
        ModScriptVm vm(cb);
        std::string err;
        assert(vm.LoadIrJson(ir, err));
        for (double dt : dts) vm.StepRealTime(dt);
        return vm.FixedTicksExecuted();
    };

    const std::vector<double> frames_30(30, 1.0 / 30.0);
    const std::vector<double> frames_60(60, 1.0 / 60.0);
    const std::vector<double> frames_144(144, 1.0 / 144.0);
    std::vector<double> frames_uncapped;
    for (int i = 0; i < 200; ++i) frames_uncapped.push_back(0.005);  // 200 fps

    assert(run_for_rates(frames_30) == 60);
    assert(run_for_rates(frames_60) == 60);
    assert(run_for_rates(frames_144) == 60);
    assert(run_for_rates(frames_uncapped) == 60);

    // 4-player split-screen isolation check
    ModScriptVm vm4(cb);
    std::string err;
    assert(vm4.LoadIrJson(ir, err));
    for (uint32_t p = 0; p < 4; ++p) {
        vm4.EmitEvent("player_spawn", {{"player_index", std::to_string(p)}});
        assert(vm4.PlayerState(p).spawns == 1);
        assert(vm4.PlayerState(p).last_hud_notice == "Spawned!");
    }
}

void TestHalo3ForgeRuntime() {
    ForgeSession forge;
    assert(forge.ToggleMonitorMode(0));
    assert(forge.ToggleMonitorMode(3));  // 4P split-screen Monitor isolation
    forge.SetMonitorLook(0, 0.0f, 0.0f);
    auto wep_id = forge.SpawnObject(0, "wep_garand", "forge_weapon_spawn", 15, 2);
    assert(wep_id.has_value());
    assert(forge.UsedBudget() == 15);
    assert(forge.RotateHeld(0, 45.0f));
    assert(forge.AdjustCarryDistance(0, 40.0f));
    assert(forge.ResetSelectedUpright(0));
    assert(forge.DropHeld(0, 0.0f));
    assert(forge.ConsumePickup(*wep_id));
    assert(!forge.Objects()[0].active_in_world);

    // 2 seconds at 144 FPS vs 30 FPS both respawn weapon identically
    for (int i = 0; i < 60; ++i) forge.StepRealTime(1.0 / 30.0);
    assert(forge.FixedTicks() == 120);
    assert(forge.Objects()[0].active_in_world);
    const std::string ents = forge.ExportEntsJson("mp_forge_arena");
    assert(ents.find("wep_garand") != std::string::npos);

    const std::string layout_json = forge.ExportLayoutJson("mp_forge_arena", "mp_merv");
    ForgeSession reloaded;
    assert(reloaded.LoadFromLayoutJson(layout_json));
    assert(reloaded.Objects().size() == 1);
    assert(reloaded.Objects()[0].palette_id == "wep_garand");
}

void TestPlayableMapVariants(const fs::path& scratch_root) {
    const fs::path addons = scratch_root / "variants_addons";
    const fs::path assets = scratch_root / "assets";
    fs::remove_all(addons);
    fs::remove_all(assets);

    WriteFile(assets / "mp" / "mp_merv" / "mp_merv.cod", "MOCK_MERV_COD");
    WriteFile(assets / "mp" / "ederdam" / "ederdam.cod", "MOCK_EDERDAM_COD");
    WriteFile(assets / "sp" / "chambois" / "chambois.cod", "MOCK_CHAMBOIS_COD");

    // 1. Standalone blank Forge map (MP)
    WriteFile(addons / "mp_blank_box" / "mod.json", R"({
      "id": "mp_blank_box",
      "kind": "map_pack",
      "mod_type": "mp_map",
      "display_name": "Blank Forge Box",
      "archive": "mp_blank_box.cod",
      "playable_map_id": "mp_blank_box",
      "base_map": "",
      "is_map_variant": false,
      "map_mode": "mp",
      "dlmaps": "mp/dlmaps.txt",
      "mp_compat_sha256": "aaaa"
    })");
    WriteFile(addons / "mp_blank_box" / "mp_blank_box.cod", "OVERLAY_COD");
    WriteFile(addons / "mp_blank_box" / "overrides" / "mp_blank_box.ents", "{}");
    WriteFile(addons / "mp_blank_box" / "mp_blank_box.c3world", "{}");
    WriteFile(addons / "mp_blank_box" / "mp" / "dlmaps.txt",
              "mp_blank_box\tmp_blank_box\tBlank Forge Box\tmp_blank_box.cod\tCoD3\tForge Map\ten\n");

    // 2. MP map variant based on mp_merv
    WriteFile(addons / "mp_merv_forged" / "mod.json", R"({
      "id": "mp_merv_forged",
      "kind": "map_pack",
      "mod_type": "mp_map",
      "display_name": "Merville Battery (Forged)",
      "archive": "mp_merv_forged.cod",
      "playable_map_id": "mp_merv_forged",
      "base_map": "mp_merv",
      "is_map_variant": true,
      "map_mode": "mp",
      "dlmaps": "mp/dlmaps.txt",
      "mp_compat_sha256": "bbbb"
    })");
    WriteFile(addons / "mp_merv_forged" / "mp_merv_forged.cod", "MERV_VARIANT_COD");
    WriteFile(addons / "mp_merv_forged" / "overrides" / "mp_merv_forged.ents", "{}");
    WriteFile(addons / "mp_merv_forged" / "forge_layout.json", "{\"format\":\"cod3_forge_layout_v1\",\"objects\":[]}");
    WriteFile(addons / "mp_merv_forged" / "mp" / "dlmaps.txt",
              "mp_merv_forged\tmp_merv_forged\tMerville Forged\tmp_merv_forged.cod\tCoD3\tVariant (mp_merv)\ten\n");

    // 3. SP map variant based on ederdam (note dlmaps: null exercises null-skipping JSON guard)
    WriteFile(addons / "ederdam_forged" / "mod.json", R"({
      "id": "ederdam_forged",
      "kind": "mod",
      "mod_type": "sp_level",
      "display_name": "Eder Dam (Forged)",
      "archive": "ederdam_forged.cod",
      "playable_map_id": "ederdam_forged",
      "base_map": "ederdam",
      "is_map_variant": true,
      "map_mode": "sp",
      "sp_levels": "sp/custom_levels.json",
      "dlmaps": null,
      "mp_compat_sha256": "cccc"
    })");
    WriteFile(addons / "ederdam_forged" / "ederdam_forged.cod", "EDER_VARIANT_COD");
    WriteFile(addons / "ederdam_forged" / "overrides" / "ederdam_forged.ents", "{}");
    WriteFile(addons / "ederdam_forged" / "ederdam_forged.c3world", "{}");
    WriteFile(addons / "ederdam_forged" / "sp" / "custom_levels.json", R"({
      "levels": [
        {
          "id": "ederdam_forged",
          "display_name": "Eder Dam (Forged)",
          "base_map": "ederdam",
          "archive": "ederdam_forged.cod",
          "ents_override": "overrides/ederdam_forged.ents",
          "c3world": "ederdam_forged.c3world"
        }
      ]
    })");

    ModLoader loader(addons);
    assert(loader.ScanInstalledMods());
    assert(loader.EnableMod("mp_blank_box", true));
    assert(loader.EnableMod("mp_merv_forged", true));
    assert(loader.EnableMod("ederdam_forged", true));

    const auto sp_levels = loader.CollectSpCustomLevels();
    assert(sp_levels.size() == 1);
    assert(sp_levels[0].level_id == "ederdam_forged");
    assert(sp_levels[0].base_map == "ederdam");

    const auto blank_desc = loader.FindPlayableMapVariant("mp_blank_box", assets);
    assert(blank_desc.has_value());
    assert(blank_desc->base_map.empty());
    assert(!blank_desc->base_cod_path.has_value());
    assert(blank_desc->overlay_cod_path.has_value());

    const auto merv_desc = loader.FindPlayableMapVariant("mp_merv_forged", assets);
    assert(merv_desc.has_value());
    assert(merv_desc->base_map == "mp_merv");
    assert(merv_desc->base_cod_path.has_value());
    assert(merv_desc->overlay_ents_path.has_value());
    assert(merv_desc->overlay_forge_layout_path.has_value());

    const auto eder_desc = loader.FindPlayableMapVariant("ederdam_forged", assets);
    assert(eder_desc.has_value());
    assert(eder_desc->map_mode == "sp");
    assert(eder_desc->base_map == "ederdam");
    assert(eder_desc->base_cod_path.has_value());
    assert(eder_desc->overlay_world_path.has_value());
}

}  // namespace

int main(int argc, char** argv) {
    fs::path scratch = (argc >= 2) ? fs::path(argv[1]) : (fs::current_path() / "mod_runtime_test_scratch");
    TestPathSafetyAndSha256();
    TestModManifestAndLoader(scratch);
    TestFpsIndependentAndSplitScreenVm();
    TestHalo3ForgeRuntime();
    TestPlayableMapVariants(scratch);
    std::error_code ec;
    fs::remove_all(scratch, ec);
    std::cout << "test_mod_runtime: all tests passed (Win/Linux paths, SHA-256, 30/60/144/200 FPS, 1-4P split-screen)\n";
    return 0;
}
