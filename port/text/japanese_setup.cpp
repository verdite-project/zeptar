// The first-start setup (port/ui/setup.cpp) in Japanese (ui_text.h). The rules are japanese_settings.cpp's
#include "ui_text.h"

namespace ui_text {

namespace {

constexpr Translation entries[] = {
    {"Presets", "プリセット"},
    {"Choose a preset. You can change every setting later with F1.", "プリセットを選んでください。設定は後からF1で変更できます。"},
    {"Changes apply immediately.", "変更はすぐに反映されます。"},
    {"The keyboard, mouse and controller always work together. Change keys and buttons in F1 > Key Bindings.",
     "キーボード、マウス、コントローラーは同時に使えます。キーとボタンは、F1の「キー設定」で変更できます。"},
    {"Bug fixes and changes to the original are off, but for Seamless Doors and Enemy Tracking in Modern.",
     "不具合の修正とPS1版からの変更はオフです。「モダン」では、シームレスな扉と敵の追従だけがオンになります。"},
    {"Map and HUD", "マップとHUD"},
    {"The map and item stats are off in every preset.", "マップとアイテムの詳細は、どのプリセットでもオフです。"},
    {"Finish", "完了"},
    {"Open this menu at any time with F1 (L3 + R3 on a controller).",
     "このメニューは、いつでもF1（コントローラーではL3 + R3）で開けます。"},
    {"Conveniences", "便利な機能"},
    {"Changes to the Original", "PS1版からの変更"},

    {"The PS1's look, frame rate and controls.", "画質、フレームレート、操作がPS1版と同じです。"},
    {"4:3 at 240p with the original frame rate, controller layout and gameplay.",
     "4:3、240pで表示し、フレームレート、ボタン配置、ゲーム内容もPS1版と同じです。"},
    {"Balanced", "バランス"},
    {"Sharp and smooth in 4:3. Original gameplay.", "4:3のまま鮮明で滑らかです。ゲーム内容はPS1版と同じです。"},
    {"High resolution, high FPS, MSAA, twin-stick controls, Instant Menus and Skip Blackout. Gameplay is unchanged.",
     "高解像度、高FPS、MSAA、ツインスティック操作、メニューのロード省略、暗転の省略がオンになります。ゲーム内容は変わりません。"},
    {"Balanced with widescreen, seamless doors and conveniences.",
     "「バランス」にワイド画面、シームレスな扉、便利な機能を加えます。"},
    {"Adds widescreen, Seamless Doors, Enemy Tracking, Geometry Fixes, Status Timers, Auto Unlock and Potions First. The map, item stats "
     "bug fixes and other gameplay changes stay off until you turn them on.",
     "ワイド画面、シームレスな扉、敵の追従、地形の修正、状態の残り時間、自動で開錠、薬を先頭に表示、が加わります。マップ、アイテムの詳細、不具合の修正などはオフのままです。"},
    {"Current Settings", "現在の設定"},
    {"No changes.", "何も変更しません。"},
    {"Continues without changing any settings.", "設定を変えずに進みます。"},
    {"Skip", "スキップ"},
    {"Starts the game with your current settings. You can change them later with F1.",
     "現在の設定でゲームを始めます。設定は後からF1で変更できます。"},
    {"Restores your previous settings and closes the setup.", "設定を元に戻し、初期設定を閉じます。"},
    {"Compare", "比較"},
    {"Previews the view with every setting on this page off. Your settings are not changed.",
     "このページの設定をすべてオフにした画面を表示します。設定は変わりません。"},
    {"Input Device", "入力機器"},
    {"Chooses which settings this page shows. The keyboard, mouse and controller always work.",
     "このページに表示する設定を選びます。キーボード、マウス、コントローラーはいつでも使えます。"},
    {"Next", "次へ"},
    {"Goes to the next page.", "次のページに進みます。"},
    {"Closes the setup and continues to the game.", "初期設定を閉じ、ゲームに進みます。"},
    {"Loading preview...", "プレビューを読み込んでいます..."},
    {"Preview unavailable.", "プレビューを表示できません。"},
    {"Current preset: {0}.", "現在のプリセット: {0}"},
};

} // namespace

const Table japanese_setup = entries;

} // namespace ui_text
