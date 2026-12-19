#include "MenuBar.h"

namespace micchain
{
std::vector<TrayItem> buildTrayMenuModel(const TrayState& s)
{
    TrayItem presets { "Presets", TrayId::presetBase - 1, false, !s.presets.isEmpty(), {} };
    for (int i = 0; i < s.presets.size(); ++i)
        presets.children.push_back({ s.presets[i], TrayId::presetBase + i, s.presets[i] == s.currentPreset, true, {} });
    return {
        { s.status, -1, false, false, {} },
        { {}, 0, false, true, {} },
        { "Listening: Off", TrayId::listenOff, s.mode == ListenMode::Off, true, {} },
        { "Listening: On", TrayId::listenOn, s.mode == ListenMode::On, true, {} },
        { "Listening: Auto", TrayId::listenAuto, s.mode == ListenMode::Auto, s.autoAvailable, {} },
        { "Compare: Raw mic", TrayId::rawCompare, s.rawCompare, true, {} },
        presets,
        { "Open MicChain", TrayId::open, false, true, {} },
        { "Launch at Login", TrayId::login, s.launchAtLogin, true, {} },
        { {}, 0, false, true, {} },
        { "Quit", TrayId::quit, false, true, {} },
    };
}
}
