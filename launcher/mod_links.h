// zeptar:// links given to this launcher by the system, for this user (docs/LAUNCHER.md, "Mods from verdite.org").
// mod_links_linux.cpp: a desktop entry of its own, made the handler with xdg-mime. mod_links_windows.cpp: the registry's
// HKEY_CURRENT_USER\Software\Classes\zeptar, as the installer writes it. CMake compiles the one for the system.
#pragma once

namespace launcher {

// At each start of a release; does nothing when they are already this copy's. A failure is logged.
void register_mod_links();

} // namespace launcher
