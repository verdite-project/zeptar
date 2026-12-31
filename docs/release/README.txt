Zeptar: a native PC port of Shadow Tower (PlayStation)
https://github.com/verdite-project/zeptar

This is a preview release: expect bugs, and settings and keys that change before 1.0.

YOU NEED YOUR OWN DISC IMAGE
  No game data is included. You need a disc image of Shadow Tower for North America (SLUS-00863) or Japan
  (SLPS-01420): a .cue with its .bin, a .bin or an .iso. Convert a .chd with: chdman extractcd -i game.chd -o game.cue

FIRST START
  1. Start zeptar-launcher (Zeptar in the Start menu after the installer; the AppImage runs it directly).
  2. Choose your disc image: drop the .cue on the window, click to browse, or type the path. It is read in place,
     never copied.
  3. The game opens Setup. Choose a preset (Original, Balanced or Modern), check
     Controls and Display, then choose Finish. Later starts go straight into the game.

UNDUB (JAPANESE VOICES, ENGLISH TEXT)
  Needs both releases. With the North American disc as the game's disc, run zeptar-launcher --launcher and choose the
  Japanese disc (.cue or .bin) under Undub. With the Japanese disc it is the reverse: English voices, Japanese text.

KEYS (rebind or reset them in F1 > Key Bindings)
  F1                 Options (all settings; General > Run Setup runs Setup again)
  W A S D, mouse     Move, turn and look (or the arrow keys, PageUp, PageDown)
  Mouse buttons      Right hand (attack), left hand (or Space, Left Ctrl)
  1, 2               Magic, right or left hand
  R, T               Swap weapon, right or left hand
  Mouse wheel, Q     Choose a quick item (or Z, C), use it
  E                  Interact; confirm in menus (or Enter)
  Escape or Tab      Game menu; go back in menus, skip movies
  P                  Pause
  F2, F4             Quick save, quick load
  M, X               Map; item stats on item screens (when turned on in F1)
  `  (hold)          Fast forward
  F11, Alt+Enter     Fullscreen
  A controller works too: shoulder buttons for the hands, triggers for magic, the D-pad and B for quick items,
  Start opens and closes the menu, L3 + R3 opens Options. F1 > Controls > Controller Layout has the PS1's own
  buttons (Original), and Modern (Triggers) with the hands on the triggers.
  Full list: https://github.com/verdite-project/zeptar/blob/main/docs/CONTROLS.md

SAVES AND SETTINGS
  Settings, saves and the log (zeptar.log) are in the data folder:
    Windows  %APPDATA%\zeptar
    Linux    ~/.local/share/zeptar
  zeptar-launcher --launcher opens the launcher's home page: Play, change the disc, open the data folder, update.

UPDATES
  The launcher checks GitHub for a newer release while you play. The title screen or the next start offers it; F1 > General
  also shows it and can check at once. Updating keeps your settings and saves. Only releases signed with the project's key are installed.

REPORTING A PROBLEM
  F1 > Report a Problem > Create Report saves a zip and opens a GitHub issue form. Attach the zip and describe what
  happened. If the game closes with an error, the launcher's Report problem does the same.

RUNNING THE GAME WITHOUT THE LAUNCHER
  zeptar --disc PATH, or plain zeptar once the launcher has remembered the disc.

LICENSE
  Zeptar and the decompilation it is built from are MIT-licensed. Neither grants any rights to FromSoftware's game or
  Sony's libraries. The licenses of everything in this package are in licenses/.
