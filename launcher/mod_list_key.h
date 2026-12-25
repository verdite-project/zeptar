// The public half of the key verdite.org signs its list of mods with (its tools/mod-sync/sign.ts; made 2026-11-30, its
// docs/MODS.md). It vouches for the list, not for a Zeptar release (deploy/release-key.pub). With another key here,
// launchers built before refuse every entry it signs.
#pragma once

#include <string_view>

namespace launcher {

inline constexpr std::string_view mod_list_key_hex = "28e42a4cdc831779bdd298305d95bdb9e6bed99fe0b3177ea15e4d2609328e67";

} // namespace launcher
