/*
 * --fx-test STEP[,STEP...] (port/platform/fx_test.c, game/st_fx_test.c; tools/fx-compare, docs/FX_COMPARE.md): a
 * dev and test hook that makes the game show its effects on demand, in play, at the area's frame hook. Each step is
 * taken once its vblank has come and the step before it was taken:
 *   V:list           log the area's creature types: kind, name, live entries, the effect kinds their attack
 *                    scripts (command 48) spawn ("[fx] type ..."), and the player's magic kinds
 *   V:cast:KIND[:D]  a live creature whose attack script spawns effect KIND is put D units (default: in its
 *                    reach) in front of the viewer, facing him, and starts that script: the game's own attack
 *                    then plays and spawns the effect at its hit frames, as when it attacks
 *   V:spawn:KIND[:D[:DY]]  effect_spawn_attack(KIND) from such a creature, at D (default 2048) in front of the
 *                    viewer and DY (default -600) above his feet: the effect without the creature's animation
 *   V:magic:KIND[:0] the player's magic KIND (0..17): player_load_magic into the right hand's magic (unless it is
 *                    loaded), enough MP, player_cast_magic (the shots then fire as a cast's do); with :0 only loaded
 *   V:heal           from now on the viewer's HP and MP are refilled each frame (long runs under attack)
 *   V:still          from now on the other creatures do not move (their positions are put back each frame)
 *   V:trace:N        log the live effects (slot, kind, draw mode, position) for N frames
 * Game state changes: a test and dev hook only (none of it runs without the option).
 */
#ifndef PORT_FX_TEST_H
#define PORT_FX_TEST_H

#ifdef __cplusplus
extern "C" {
#endif

enum { PORT_FX_LIST, PORT_FX_CAST, PORT_FX_SPAWN, PORT_FX_MAGIC, PORT_FX_HEAL, PORT_FX_STILL, PORT_FX_TRACE };
typedef struct {
    unsigned int vblank;
    int op;
    int arg[3];
    int n_args;
} PortFxStep;
int port_fx_parse_option(int argc, char **argv, int *i);
const char *port_fx_usage(void);
/* the next step if it is due at `vblank` (it is then taken: 1), else 0 */
int port_fx_test_take(unsigned int vblank, PortFxStep *out);
/* any --fx-test steps given */
int port_fx_test_on(void);
/* game/st_fx_test.c, from the area's frame hook (game/st_overlay.c): takes the steps due */
void st_fx_test_frame(void);

#ifdef __cplusplus
}
#endif

#endif
