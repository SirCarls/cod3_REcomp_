#pragma once

#include "mod_loader.h"
#include "mod_script_vm.h"

#include <string>

namespace cod3::mods {

// Pure C++ abstraction over F2 ImGui widgets so this tab is testable standalone without ImGui links.
class ModsUiDrawer {
public:
    virtual ~ModsUiDrawer() = default;
    virtual void Text(const std::string& line) = 0;
    virtual bool Checkbox(const std::string& label, bool& value) = 0;
    virtual bool Button(const std::string& label) = 0;
    virtual void SameLine() = 0;
    virtual void Separator() = 0;
};

// Controller for F2 > Mods tab (shared between SP cod3 and MP cod3mp + 1-4P split-screen status).
class F2ModsTab {
public:
    F2ModsTab(ModLoader& loader, ModScriptVm& vm, bool is_multiplayer, std::filesystem::path userdata_root);

    bool HasDirtyChanges() const { return dirty_; }
    void Draw(ModsUiDrawer& ui, uint32_t active_local_players);

private:
    ModLoader& loader_;
    ModScriptVm& vm_;
    bool is_multiplayer_ = false;
    std::filesystem::path userdata_root_;
    bool dirty_ = false;
};

}  // namespace cod3::mods
