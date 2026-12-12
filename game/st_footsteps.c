/*
 * Mute Footsteps (docs/AUDIO.md "Mute Footsteps"): which voice holds one of the player's own footsteps, read only.
 *
 * The player's steps are play_footstep_sound (decomp src/game/sound/sound.c), the only caller of which is
 * player_update_walk's step timer (src/game/player/player_motion.c: footstep_timer below 0, by walk_speed): sound
 * SOUND_FOOTSTEP, SOUND_FOOTSTEP_2 or SOUND_FOOTSTEP_3 by the floor (17, 18, 19; include/game/sound/sound_ids.h),
 * through sound_play -> sound_key_on, which writes the sound id into sound_state.voices[voice] right after
 * SsUtKeyOn. No other code plays these ids: creatures' sounds are model_slot * 10 + 48 + n
 * (src/maps/common/creature_actions.c, src/game/creature/creature_damage.c), objects' type * 3 + 208..210
 * (src/game/object/objects_update.c) or + 1108 (src/game/world/world_objects.c), effects' 28..36, the player's
 * hands' 22 and up (viewer.slot_sounds), the landing 20. The id names the step exactly, with no hook in the game.
 */
#include <kf/lib/types.h>
#include <kf/lib/null.h>
#include <sys/types.h>
#include <LIBGTE.H>
#include <game/core/data.h>
#include <game/sound/sound_ids.h>
#include <port/gameplay.h>

extern int port_program_current; /* game/st_overlay.c: 3 is ST.EXE (game/st_programs.c) */

int st_voice_is_muted_footstep(int voice) {
    int id;

    if (!port_mute_footsteps_enabled() || port_program_current != 3 || voice < 0 || voice >= 24) {
        return 0;
    }
    id = sound_state.voices[voice] & 0x7ff;
    return id == SOUND_FOOTSTEP || id == SOUND_FOOTSTEP_2 || id == SOUND_FOOTSTEP_3;
}
