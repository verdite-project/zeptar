// The Load, Save and New Game screens (port/ui/save_screen.cpp), in lines of about 14 characters a row in Japanese (ui_text.h). The rules are japanese_settings.cpp's
#include "ui_text.h"

namespace ui_text {

namespace {

constexpr Translation entries[] = {
    {"Quick", "クイック"},
    {"Save", "セーブ"},
    {"Save {#0}", "セーブ{#0}"},
    {"Cleared", "クリア"},
    {"{0} Cleared", "{0} クリア"},
    {"{#0} save", "{#0}件"},
    {"{0}: {#1} save", "{0}: {#1}件"},
    {"{0}: {#1} saves", "{0}: {#1}件"},
    {"{#0} saves", "{#0}件"},
    {"{#0} slot", "スロット{#0}個"},
    {"{#0} slots", "スロット{#0}個"},
    {"Slot {#0}", "スロット{#0}"},
    {"{0} (new)", "{0}（新規）"},
    {"Choose a slot", "スロットを選択"},
    {"Today {#0}", "今日 {#0}"},
    {"Yesterday {#0}", "昨日 {#0}"},
    {"{0}, Today {#1}", "{0}、今日 {#1}"},
    {"{0}, Today {#1}.", "{0}、今日 {#1}"},
    {"{0}, Yesterday {#1}", "{0}、昨日 {#1}"},
    {"{0}, Yesterday {#1}.", "{0}、昨日 {#1}"},
    {"{0}, {#1}-{#2}-{#3} {#4}", "{0}、{#1}-{#2}-{#3} {#4}"},
    {"{0}, {#1}-{#2}-{#3} {#4}.", "{0}、{#1}-{#2}-{#3} {#4}"},
    {"AN AREA OF A MOD", "MODのエリア"},
    {"THAT IS NOT ON", "（MODはオフ）"},
    {"An area of a mod that is not on", "オフになっているMODのエリア"},

    {"No saves in this slot yet", "このスロットにセーブはありません"},
    {"Could not delete the save", "セーブを削除できませんでした"},
    {"Some saves in the slot could not be deleted", "一部のセーブを削除できませんでした"},
    {"Could not save the name", "名前を保存できませんでした"},
    {"Other slots are kept", "他は残ります"},
    {"Active", "使用中"},
    {"Nothing saved yet", "セーブなし"},
    {"New Save", "新しいセーブ"},
    {"In a new slot", "新しいスロット"},
    {"Other saves are kept", "他は残ります"},
    {"Saves", "セーブ数"},
    {"Time", "時間"},
    {"Played", "日時"},
    {"Kills", "撃破"},

    {"Starting here deletes this slot's saves.", "始めると、このスロットのセーブは消えます。"},
    {"The new game starts in Slot {#0}.", "スロット{#0}で新しく始めます。"},
    {"This is the active slot.", "使用中のスロットです。"},
    {"Loading a save makes this the active slot.", "ロードすると、このスロットに切り替わります。"},
    {"Adds a save to {0}, the active slot.", "使用中の{0}にセーブを追加します。"},
    {"Makes {0} active, for quick saves too.", "{0}に切り替えます。クイックセーブ先も変わります。"},
    {"From another build: loads like a normal save.", "別のビルドのデータです。通常のセーブとしてロードします。"},
    {"Game cleared. New Game+ can start from it.", "クリア済みです。NEW GAME+を始められます。"},
    {"Cleared. New Game+ starts from the title.", "クリア済みです。NEW GAME+はタイトル画面から始めます。"},
    {"The exact moment, creatures included.", "クリーチャーも含めて、セーブした瞬間から再開します。"},
    {"Saved at a save point.", "セーブポイントで記録しました。"},

    {"All its saves are deleted. This cannot be undone.", "中のセーブもすべて消えます。元に戻せません。"},
    {"Overwrite this save?", "このセーブに上書きしますか？"},
    {"Delete this save?", "このセーブを削除しますか？"},
    {"This cannot be undone.", "元に戻せません。"},
    {"Delete this slot?", "このスロットを削除しますか？"},
    {"Delete these saves and start?", "セーブを削除して始めますか？"},
    {"Rename slot", "スロット名の変更"},
    {"Type a name. Left empty: \"Slot {#0}\".", "名前を入力してください。空欄では「スロット{#0}」になります。"},
    {"Start New Game+?", "NEW GAME+を始めますか？"},
    {"Start New Game+{#0}?", "NEW GAME+{#0}を始めますか？"},
    {"Kept: gear, consumables, Cunes, creature book, versus creatures.",
     "引き継ぐもの: 装備、消費アイテム、クーン、クリーチャーブック、対戦用クリーチャー"},
    {"Reset: stats, keys, story items, Soul Pods, the tower.",
     "最初に戻るもの: 能力値、鍵、ストーリーのアイテム、ソウルポット、塔の状態"},
    {"Starts in Slot {#0} (new). This save stays as it is.", "新しいスロット{#0}で始めます。このセーブは残ります。"},
    {"YES", "はい"},
    {"NO", "いいえ"},
    {"NO PICTURE", "画像なし"},

    {"Keep", "決定"},
    {"Choose", "選択"},
    {"Start", "開始"},
    {"Open", "開く"},
    {"Load", "ロード"},
    {"New Game", "はじめから"},
    {"Rename", "名前変更"},
    {"Delete", "削除"},
    {"Slot", "スロット"},
};

} // namespace

const Table japanese_saves = entries;

} // namespace ui_text
