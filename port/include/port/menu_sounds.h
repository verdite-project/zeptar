/* The game's own menu sounds for the player menu (port/ui/player_menu.cpp, docs/F1_MENU.md).

   Shadow Tower's menus play four sounds (play_cursor_sound, play_confirm_sound, play_cancel_sound and
   play_refuse_sound in decomp src/game/sound/sound.c): sounds 11..14 of its sound table, through sound_key_on, at
   the game's sound effects volume. The player menu plays the same ones without touching the game: each is played on
   a copy of the sound library's and the SPU's state (saved, the one voice keyed on with every other voice silent,
   rendered, the state loaded back), and the samples go to a sound stream of their own, which plays while the menu
   holds the game still (the game's own stream is paused then).

   Where the game has no sounds loaded (the front end: STR.EXE's logos and movies, TITLE.EXE, OPTXT.EXE, END.EXE;
   ST.EXE before its first area, or while it loads them again) the same tones come from the disc: the sound table
   (FDAT.T member 480, its sixth block) and the common bank (members 482 and 483, as area_load's
   sound_bank_load(ARCHIVE_FDAT, 482, 0) loads them into slot 0 at SPU 0x1000), opened on the copy after a fresh
   SsInit, at the game's first sound effects volume (63, player_init). Nothing is played at an in-game sound effects
   volume of 0, or with no audio device (headless, --no-audio); the samples are still made and measured then, for
   the tests' log line.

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

/* (game/st_menu_sounds.c) the tone the game would play for it now; 0, -2 when its sounds are not loaded (or are
   loading again), or -1 when the game would play nothing (the volume at 0) */
int st_menu_sound_tone(PortMenuSound sound, PortMenuTone *out);

/* (port/sdk/snd.c) SsUtKeyOn's key-on, flushed to the SPU at once: the voice, or -1 */
short port_snd_key_on_flushed(short vab, short prog, short tone, short note, short voll, short volr);

/* (port/sdk/snd.c) libsnd and the SPU started afresh and a bank (its header, which it writes into, and its body)
   opened at spu_addr and sent: the bank's id, or -1 (the front end's sounds: port/platform/menu_sound.c) */
short port_snd_open_bank_alone(unsigned char *header, const unsigned char *body, unsigned long spu_addr);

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
