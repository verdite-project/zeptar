/*
 * The F1 menu (port/ui/menu.cpp, docs/F1_MENU.md): Dear ImGui over the game's picture, drawn into the window
 * after the picture of either renderer (never into a record's target, so never in --dump-frames, --dump-pictures
 * or --render-compare). Its settings are the settings file's keys (render_set_option); its tools tab calls the
 * save states', quick saves' and teleport's own functions.
 *
 * Everything runs on the host's stack at the vblank (platform_vblank and what it calls). Host code.
 */
#ifndef PORT_MENU_H
#define PORT_MENU_H

#ifdef __cplusplus
extern "C" {
#endif

/* --ui-open TAB, --ui-shot TAB@VBLANK[,...], --ui-shot-dir DIR, --ui-set VBLANK:KEY=VALUE[,...]; 1: taken */
int menu_parse_option(int argc, char **argv, int *i);
const char *menu_usage(void);

/* the GPU the menu draws with: the window's (port/ui/menu_gpu.h) */
enum { MENU_GPU_GL, MENU_GPU_GLES, MENU_GPU_VULKAN };

/* after the window's GPU is ready (its GL context current, or the Vulkan renderer open: port/platform/display_*.c),
 * menu_gpu one of MENU_GPU_*: 0 when ready. Headless it starts only when an --ui option asks for it */
int menu_init(void *sdl_window, int menu_gpu, int headless);
/* before the GPU's context or device goes */
void menu_shutdown(void);

/* platform_sdl.c's event loop gives every event here first: 1 when the menu took it (F1, L3 + R3, and while the
 * menu is open every key, mouse and controller event but F11) */
int menu_event(const void *sdl_event);
/* the pad's buttons as the game may see them: none while the menu is open, and after it closes none of those still
 * held from the menu until they are let go */
unsigned int menu_pad_filter(unsigned int held);
/* the player menu opens on Key Bindings' controller slots (the game's BUTTON entry, taken over: controls.h); 0 when it
 * cannot (it did not start) */
int menu_open_controller_bindings(void);
/* 1 while the menu is open (the game gets no input; no fast forward) */
int menu_holds_input(void);
/* 1 while the game is to be held still: the menu is open (the developers' with its Run While Open off), it is not a headless
 * screenshot run, and no save state, quick save or teleport request waits for the game */
int menu_paused(void);
/* each vblank (host): the --ui-open, --ui-shot and --ui-set due */
void menu_vblank(void);
/* after a picture was drawn into framebuffer fbo (w x h pixels), before it is shown: the menu, the FPS counter,
 * and a --ui-shot picture when one is due */
void menu_draw(unsigned int fbo, int w, int h);

#ifdef __cplusplus
}
#endif

#endif
