// Versus mode's prompts, controls and moves (port/ui/versus_view.cpp) in Japanese (ui_text.h). The rules are japanese_settings.cpp's
#include "ui_text.h"

namespace ui_text {

namespace {

constexpr Translation entries[] = {
    {"CHOOSE", "選択"},
    {"CONTROLS", "操作"},
    {"CONTINUE", "続ける"},
    {"DETAILS", "詳細"},
    {"MOVES", "技"},
    {"MOVE", "移動"},
    {"PLACE", "置く"},
    {"REMOVE", "外す"},
    {"PAGE 1", "1ページ"},
    {"PAGE 2", "2ページ"},
    {"TO AND FROM THE OPPONENT", "相手に近づく、離れる"},
    {"TO AND FROM THE OTHER", "近づく、離れる"},
    {"CIRCLE", "回り込み"},
    {"AROUND THE OPPONENT", "相手の周りを回る"},
    {"AROUND THE OTHER", "相手の周りを回る"},
    {"WALK", "歩く"},
    {"TURN", "旋回"},
    {"FACE", "向き合う"},
    {"HOLD TO TURN TO THE OPPONENT", "長押しで相手を向く"},
    {"TURN TO THE OPPONENT", "相手を向く"},
    {"ATTACK", "攻撃"},
    {"ATTACK {#0}", "攻撃{#0}"},
    {"THEN GUARD FOR ATTACK 2", "続けてガードで攻撃2"},
    {"SPECIAL", "特殊技"},
    {"SPECIAL {#0}", "特殊技{#0}"},
    {"WHEN THE LOWER GAUGE IS FULL", "下のゲージが満タンのとき"},
    {"WHEN THE GAUGE IS FULL", "ゲージが満タンのとき"},
    {"GUARD", "ガード"},
    {"HOLD - NOT AGAINST SPECIALS", "長押し。特殊技は防げない"},
    {"NOT AGAINST SPECIALS", "特殊技は防げない"},
    {"PAUSE", "ポーズ"},
    {"MOVES ARE IN CREATURE SELECT AND THE PAUSE MENU", "技はクリーチャー選択とポーズメニューで確認できます"},
    {"NO ATTACK", "攻撃なし"},
    {"NO SPECIAL", "特殊技なし"},
    {"REFILLS IN {#0} S", "{#0}秒で回復"},
    {"DAMAGE IS FOR EACH HIT", "ダメージは1回ごとの値です"},
    {"PRESS THE SECOND BUTTON RIGHT AFTER THE FIRST", "1つ目のボタンのすぐ後に2つ目を押してください"},
    {"1P AND 2P", "1Pと2P"},
};

} // namespace

const Table japanese_versus = entries;

} // namespace ui_text
