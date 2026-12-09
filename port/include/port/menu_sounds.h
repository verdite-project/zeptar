/* The game's own menu sounds for the player menu (port/ui/player_menu.cpp, docs/F1_MENU.md).

   Shadow Tower's menus play four sounds (play_cursor_sound, play_confirm_sound, play_cancel_sound and
   play_refuse_sound in decomp src/game/sound/sound.c): sounds 11..14 of its sound table, through sound_key_on, at
   the game's sound effects volume. The player menu plays the same ones without touching the game: each is played on
   a copy of the sound library's and the SPU's state (saved, the one voice keyed on with every other voice silent,
   rendered, the state loaded back), and the samples go to a sound stream of their own, which plays while the menu
   holds the game still (the game's own stream is paused then).

   Nothing is played before the game has loaded its sounds, while it loads them again, at a sound effects volume
   of 0, or with no audio device (headless, --no-audio); the samples are still made and measured then, for the
   tests' log line.

   Host side: on the main thread, between vblanks (the menu's events and pictures). */
#ifndef PORT_MENU_SOUNDS_H
#define PORT_MENU_SOUNDS_H

#ifdef __cplusplus
extern "C" {
#endif

/* what the game's menus play them for */
typedef enum {
    PORT_MENU_SOUND_MOVE,    /* the cursor moved, a value stepped (play_cursor_sound) */
    PORT_MENU_SOUND_CONFIRM, /* a choice made, a list opened (play_confirm_sound) */
    PORT_MENU_SOUND_BACK,    /* backed out, closed (play_cancel_sound) */
    PORT_MENU_SOUND_REFUSED, /* Confirm on what cannot be done now (play_refuse_sound) */
} PortMenuSound;

/* Plays it; how many samples (44,100 a second) it made, 0 when none. Logs "[menu] sound NAME: N samples, peak P". */
int port_menu_sound(PortMenuSound sound);

/* ---- the pieces (port/platform/menu_sound.c puts them together) ---- */

/* The sound table's entry as sound_key_on would key it on: its VAB, program, tone and note, and the volume (the
   sound effects option's scaling of 128) */
typedef struct {
    short vab, prog, tone, note, volume;
} PortMenuTone;

/* (game/st_menu_sounds.c) the tone the game would play for it now; 0, or -1 when the game would play nothing (its
   sounds not loaded, loading, the volume at 0) */
int st_menu_sound_tone(PortMenuSound sound, PortMenuTone *out);

/* (port/sdk/snd.c) SsUtKeyOn's key-on, flushed to the SPU at once: the voice, or -1 */
short port_snd_key_on_flushed(short vab, short prog, short tone, short note, short voll, short volr);

/* (port/audio/audio.c) the samples (stereo, 44,100 Hz) played on the menu's own stream, in place of what it was
   playing; nothing without a device */
void audio_play_menu_sound(const short *frames, int count);

/* (port/platform/menu_sound.c, tested) the made samples made ready to play: the silence after the sound cut off and
   the last FADE samples faded out; returns the count kept */
int menu_sound_finish(short *frames, int count, int fade);

#ifdef __cplusplus
}
#endif

#endif
