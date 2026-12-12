/*
 * The player menu's sounds, the game's side (port/include/port/menu_sounds.h): which tone sound_key_on would play
 * for each of the four menu sounds, read only, with its checks (decomp src/game/sound/sound.c, sound_key_on).
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <game/core/data.h>
#include <game/sound/sound_ids.h>
#include <port/menu_sounds.h>

/* play_cursor_sound, play_confirm_sound, play_cancel_sound, play_refuse_sound */
static const int sound_ids[] = { SOUND_CURSOR, SOUND_CONFIRM, SOUND_CANCEL, SOUND_REFUSE };

int st_menu_sound_tone(PortMenuSound sound, PortMenuTone *out) {
    const StSound *snd;
    const StVabSlot *slot;
    int note;

    if ((unsigned int)sound >= sizeof sound_ids / sizeof sound_ids[0]) {
        return -1;
    }
    snd = &sound_state.sounds[sound_ids[sound] & 0x7ff];
    if (snd->slot < 0 || snd->slot >= (int)(sizeof sound_state.slots / sizeof sound_state.slots[0])) {
        return -2; /* (the table not read yet: area_load's) */
    }
    slot = &sound_state.slots[snd->slot];
    if (slot->vab == -1 || slot->vab == 254 || slot->buf == NULL || slot->buf->state == ST_SOUND_BUF_LOADING) {
        return -2;
    }
    if (game_settings.sfx_volume == 0) {
        return -1;
    }
    note = snd->note; /* (sound_play's note 0, plus the table's) */
    out->vab = slot->vab;
    out->prog = snd->prog;
    out->tone = snd->tone;
    out->note = (short)(note < 0 ? 0 : note > 127 ? 127 : note);
    out->volume = (short)(128 * game_settings.sfx_volume >> 7);
    return 0;
}
