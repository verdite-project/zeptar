/*
 * Save states (port/platform/savestate.c, docs/SAVE_STATES.md): the whole running game written to
 * a file and read back, for play (F5/F7) and for bug reports and tests (--save-state-at,
 * --load-state). Exact, but only in the build that wrote them.
 *
 * A request is taken at the next safe point, the end of a simulated vertical blank
 * (port_vblank, port/sdk/etc.c), never in the middle of the game's code. The game runs on a
 * fiber of its own with its stack at a fixed address (port/platform/fiber.c): at the safe point it
 * switches to the host's stack, which saves or replaces the game's memory, stack and the SDK's
 * state, and switches back.
 *
 * Safe to include from game-side code: no host headers, no `long`.
 */
#ifndef PORT_SAVESTATE_H
#define PORT_SAVESTATE_H

#ifdef __cplusplus
extern "C" {
#endif

typedef __typeof__(sizeof(0)) port_state_size;

#define PORT_STATE_SLOTS 10

/* Asks for a save to, or a load from, slot 0..9 at the next safe point. */
void port_state_request_save(int slot);
void port_state_request_load(int slot);
/* the same with a file (the path is copied) */
void port_state_request_save_file(const char *path);
void port_state_request_load_file(const char *path);
/* The slot F5 and F7 use (F6 and Shift+F6 change it), and F2/F4's (the same number). It is the settings file's
 * save_slot (port/render/render.c), so a session starts in the slot the last one chose; PORT_STATE_SLOT_DEFAULT
 * without the key. port_state_set_slot only sets it (out of range wraps: F6 past 9 is 0); port_state_choose_slot
 * is a player's choice (F6, the F1 menu): set, and written into the settings file (port/platform/keys.c). */
#define PORT_STATE_SLOT_DEFAULT 1
int port_state_slot(void);
void port_state_set_slot(int slot);
void port_state_choose_slot(int slot);
/* 1 while a save or load request waits for its safe point (the F1 menu lets the game run until it is taken) */
int port_state_pending(void);
/* slot's file (it may not exist) */
void port_state_slot_file(int slot, char *out, int size);
/* The last thing a request did ("State saved: slot 1", or why not), and the vblank it was set at. */
const char *port_state_message(void);
/* sets the message (a line in the log too) and shows it on the screen for a few seconds */
void port_state_notify(const char *format, ...) __attribute__((__format__(__printf__, 1, 2)));
/* the message to draw now, or NULL (port/platform/osd.c) */
const char *port_state_osd_text(void);

/* ---- The port's side ------------------------------------------------------------------------- */

/* --load-state [VBLANK:]FILE|SLOT and --save-state-at VBLANK:FILE|SLOT[,...] (port/platform/main.c).
 * 0: taken; -1: not one of them. */
int port_state_parse_option(int argc, char **argv, int *i);
const char *port_state_usage(void);
/* Starts the game (port_programs_run) on its fiber, with a load first when --load-state asks for one
 * before the game's start; never returns (port/platform/main.c). */
_Noreturn void port_state_run_game(void (*entry)(void));
/* (port_vblank's end, on the game's fiber) takes a waiting request */
void port_state_safe_point(void);

/* Each part of the PS1 side writes its state into a state, or reads it back, through one function
 * that does both: port_state_bytes copies `size` bytes at `data` into the state when saving, and
 * from it when loading. A part lists its variables in the same order either way. */
typedef struct PortStateIo PortStateIo;
struct PortStateIo {
    void (*bytes)(PortStateIo *io, void *data, port_state_size size);
    int loading;
};

static inline void port_state_bytes(PortStateIo *io, void *data, port_state_size size) {
    io->bytes(io, data, size);
}
#define PORT_STATE(io, variable) port_state_bytes((io), &(variable), sizeof(variable))

/* The parts, in the order a state holds them (port/platform/savestate.c, sync_all). Host-only
 * things (the window, the audio device, files, the --card image's copy, options, logs) are not in a
 * state; docs/SAVE_STATES.md lists what is. */
void port_memory_state(PortStateIo *io);   /* port/platform/memory.c: main RAM, scratchpad, mailbox */
void port_images_state(PortStateIo *io);   /* port/platform/images.c: every image's .data and .bss */
void port_fiber_state(PortStateIo *io);    /* port/platform/fiber.c: the game's stack */
void port_etc_state(PortStateIo *io);      /* port/sdk/etc.c: the vblank count, VSync */
void port_api_state(PortStateIo *io);      /* port/sdk/api.c: events, root counters */
void port_card_state(PortStateIo *io);     /* port/sdk/card.c: open files, the directory search */
void port_cd_state(PortStateIo *io);       /* port/sdk/cd.c, cd_stream.c: the drive, the stream ring */
void port_heap_state(PortStateIo *io);     /* port/sdk/heap.c */
void port_libc_state(PortStateIo *io);     /* port/sdk/libc.c: rand */
void port_pad_state(PortStateIo *io);      /* port/sdk/pad.c, pad_etc.c */
void port_press_state(PortStateIo *io);    /* port/sdk/press.c: LIBPRESS and the MDEC */
void port_snd_state(PortStateIo *io);      /* port/sdk/snd.c: LIBSND and LIBSPU */
void port_overlay_state(PortStateIo *io);  /* game/st_overlay.c: the overlay installed */
void port_gpu_state(PortStateIo *io);      /* port/gpu: VRAM, the drawing state, the display */
void port_gte_state(PortStateIo *io);      /* port/gte: the GTE's registers */
void port_spu_state(PortStateIo *io);      /* port/spu: registers, sound RAM, voices, reverb */
void port_xa_state(PortStateIo *io);       /* port/movie/xa_out.c: the XA decoder */
void port_audio_state(PortStateIo *io);    /* port/audio: the streams into the CD input, the clock */
void port_input_state(PortStateIo *io);    /* port/platform/input.c (comparison build): the replay */
void port_timing_state(PortStateIo *io);   /* port/sdk/timing.c (comparison build): the game's call depth */

/* Why a state cannot be taken now (NULL: it can): a memory card file is open (port/sdk/card.c);
 * the timing replay runs (comparison build). The request waits for a later vblank. */
const char *port_card_state_busy(void);

/* 1 when main RAM (memory.c) and the game's stack (fiber.c) are at their fixed addresses */
int port_memory_fixed(void);
int port_fiber_fixed(void);
/* (game) runs fn(arg) on the host's stack (port/platform/fiber.c), or at once when not on the game's
 * fiber: host work the game asks for leaves nothing on the game's stack */
void port_fiber_call_host(void (*fn)(void *), void *arg);

#ifdef __cplusplus
}
#endif

#endif
