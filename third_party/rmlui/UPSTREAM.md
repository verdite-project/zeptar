# RmlUi

[RmlUi](https://github.com/mikke89/RmlUi) 6.3 (tag `6.3`, commit `ba95ffe8bfb6370efb2cdcca927eaad4710c5413`), the
`Include` and `Source/Core` folders copied as they are (the same copy KF4 holyland vendors). MIT licence: see
`LICENSE.txt`.

It lays out and draws the player menu (`port/ui/player_menu.cpp`, docs/F1_MENU.md). Built by `cmake/rmlui.cmake`
without its FreeType font engine (`Source/Core/FontEngineDefault` is left out of the build): the menu's text is the
game's own font from the disc, through the port's font engine (`port/ui/game_font.h`).

Keep these files as they are upstream, so they can be updated by copying a newer release over them. The port's own
code goes in `port/ui/`.
