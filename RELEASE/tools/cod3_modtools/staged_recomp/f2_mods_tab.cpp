#include "f2_mods_tab.h"

#include <algorithm>

namespace cod3::mods {

F2ModsTab::F2ModsTab(ModLoader& loader, ModScriptVm& vm, bool is_multiplayer, std::filesystem::path userdata_root)
    : loader_(loader),
      vm_(vm),
      is_multiplayer_(is_multiplayer),
      userdata_root_(std::move(userdata_root)) {}

void F2ModsTab::Draw(ModsUiDrawer& ui, uint32_t active_local_players) {
    ui.Text("Installed CoD3 Mods & Custom Maps (F2 > Mods)");
    ui.Text("Lobby Handshake SHA-256: " + loader_.BuildLobbyHandshakeDigest(is_multiplayer_));
    ui.Separator();

    const auto& all = loader_.Mods();
    if (all.empty()) {
        ui.Text("No mods installed in userdata/addons/. Build one with CoD3 Mod Tools!");
    } else {
        for (size_t i = 0; i < all.size(); ++i) {
            const auto& m = all[i];
            bool checked = m.enabled;
            const std::string tag = m.manifest.display_name + " [" + m.manifest.mod_type + " v" + m.manifest.version + "]";
            if (ui.Checkbox(tag, checked)) {
                loader_.EnableMod(m.manifest.id, checked);
                dirty_ = true;
            }
            ui.SameLine();
            if (ui.Button("Up##" + m.manifest.id)) {
                if (loader_.MoveOrder(m.manifest.id, -1)) dirty_ = true;
            }
            ui.SameLine();
            if (ui.Button("Down##" + m.manifest.id)) {
                if (loader_.MoveOrder(m.manifest.id, +1)) dirty_ = true;
            }
        }
    }

    ui.Separator();
    const uint32_t count = std::min(active_local_players, kMaxLocalPlayers);
    for (uint32_t p = 0; p < count; ++p) {
        const auto& ps = vm_.PlayerState(p);
        ui.Text("P" + std::to_string(p + 1) + " script HUD: " +
                (ps.last_hud_notice.empty() ? "(idle)" : ps.last_hud_notice));
    }

    ui.Separator();
    if (ui.Button("Rescan Addons")) {
        loader_.ScanInstalledMods();
        loader_.LoadRegistry(userdata_root_);
    }
    ui.SameLine();
    if (ui.Button("Save Active Mod List")) {
        if (loader_.SaveRegistry(userdata_root_)) dirty_ = false;
    }
}

}  // namespace cod3::mods
