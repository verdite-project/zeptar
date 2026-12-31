/* The hidden run behind the setup's Lighting page (port/platform/setup_preview_child.h). */
#include "setup_preview_child.h"

#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#else
#include <signal.h>
#include <unistd.h>
#endif

#include <audio.h>
#include <port/disc.h>
#include <port/disc_fixes.h>
#include <port/disc_release.h>
#include <port/host.h>
#include <port/images.h>
#include <port/memory.h>
#include <port/quicksave.h>
#include <port/savestate.h>
#include <port/setup_preview.h>

#include "../render/render.h"

/* The view: the chapel with the altar in area 4 (viewer.position, viewer.view_rot), the owner's choice of 12-19 */
#define VIEW_AREA 4
static const int view_position[3] = { 265471, 260544, 297310 };
static const int view_rotation[3] = { 4037, 1028, 0 };

/* the ticks played at the spot before the scene is taken: the entry's fade and the streamed textures are done */
#define SETTLE_TICKS 30
/* about 400 vblanks are needed; a run that goes on longer gives up */
#define VBLANKS_MAX 6000

extern unsigned int port_frame_hook_calls; /* game/st_overlay.c */

static FILE *out; /* where the scene goes (the program's output; NULL: not this run) */
static enum { STARTING, GOING, THERE } phase;
static unsigned int there_at;

int port_setup_preview_run(const char *disc, void (*programs)(void)) {
    int fd;

    /* the output kept for the scene alone: what the program prints goes to its errors */
    fflush(stdout);
#ifdef _WIN32
    fd = _dup(1);
    _dup2(2, 1);
    if (fd >= 0) {
        _setmode(fd, _O_BINARY);
        out = _fdopen(fd, "wb");
    }
#else
    fd = dup(1);
    dup2(2, 1);
    signal(SIGPIPE, SIG_IGN); /* (the setup closed meanwhile: the write fails) */
    out = fd >= 0 ? fdopen(fd, "wb") : NULL;
#endif
    if (out == NULL) {
        return 1;
    }
    port_options.disc = disc;
    port_options.headless = 1;
    port_options.skip_frontend = 1;
    port_options.max_vblanks = VBLANKS_MAX;
    render_settings.settings_path = "none"; /* (neither read nor written) */
    port_install_crash_handler();
    port_memory_init();
    port_images_init();
    if (port_disc_open(port_options.disc) != 0 || render_options_done() != 0) {
        return 1;
    }
    port_disc_release_read();
    port_disc_fixes_start();
    /* no platform_init: no SDL, window, GPU or menu, and nothing is drawn (the records are kept all the same) */
    audio_no_device();
    audio_init(0);
    port_state_run_game(programs);
}

static _Noreturn void finish(void) {
    size_t size = 0;
    void *data = render_record_pack(render_latest(), &size);
    int ok = data != NULL && fwrite(data, 1, size, out) == size && fflush(out) == 0;

    port_exit(ok ? 0 : 1, ok ? "the preview's scene is written" : "the preview's scene cannot be written");
}

void port_setup_preview_vblank(void) {
    PortQuickInfo at;

    if (out == NULL) {
        return;
    }
    switch (phase) {
    case STARTING:
        if (port_frame_hook_calls > 0 && st_quick_where(&at)) {
            if (!port_teleport_exact(VIEW_AREA, view_position, view_rotation[1])) {
                port_exit(1, "the preview's spot cannot be reached");
            }
            phase = GOING;
        }
        break;
    case GOING:
        if (port_quick_wanted() == PORT_QUICK_NONE && st_quick_where(&at)) {
            if (at.area != VIEW_AREA) {
                port_exit(1, "the preview's spot was not reached");
            }
            phase = THERE;
            there_at = port_frame_hook_calls;
        }
        break;
    case THERE:
        st_setup_preview_hold(view_position, view_rotation);
        if (port_frame_hook_calls - there_at >= SETTLE_TICKS && render_view_has_world()) {
            finish();
        }
        break;
    }
}
