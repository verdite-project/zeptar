/*
 * LIBAPI's kernel calls: events, root counters and critical sections. The game
 * opens one event that matters, the vertical-blank root counter (RCntCNT3) with
 * its handler (vsync_handler: frame counters, controller read); its handler runs
 * on each simulated vertical blank. Memory card events are in card.c.
 */
#include <kf/lib/null.h>
#include <LIBSN.H>
#include <psyq/kernel.h>
#include <port/replay.h>
#include <port/stubs.h>
#include <port/savestate.h>
#include "sdk.h"

#define MAX_EVENTS 16

typedef struct {
    unsigned long desc;
    long spec;
    long mode;
    long (*func)(void);
    int open;
    int enabled;
    int fired; /* a pending EvMdNOINTR event TestEvent has not seen */
} Event;

static Event events[MAX_EVENTS];

long OpenEvent(unsigned long desc, long spec, long mode, long (*func)(void)) {
    int i;

    for (i = 0; i < MAX_EVENTS; i++) {
        if (!events[i].open) {
            events[i].desc = desc;
            events[i].spec = spec;
            events[i].mode = mode;
            events[i].func = func;
            events[i].open = 1;
            events[i].enabled = 0;
            events[i].fired = 0;
            return 0xf1000000 | i;
        }
    }
    return -1;
}

static Event *event_of(long id) {
    int i = (int)(id & 0xffff);

    return (id & 0xff000000) == 0xf1000000 && i < MAX_EVENTS && events[i].open ? &events[i] : NULL;
}

long CloseEvent(long id) {
    Event *e = event_of(id);

    if (e != NULL) {
        e->open = 0;
    }
    return 1;
}

long EnableEvent(long id) {
    Event *e = event_of(id);

    if (e != NULL) {
        e->enabled = 1;
    }
    return 1;
}

long DisableEvent(long id) {
    Event *e = event_of(id);

    if (e != NULL) {
        e->enabled = 0;
    }
    return 1;
}

long TestEvent(long id) {
    Event *e = event_of(id);

    if (e != NULL && e->fired) {
        e->fired = 0;
        return 1;
    }
    return 0;
}

/* raises every enabled event of this class and kind (card.c) */
void port_event_deliver(unsigned long desc, long spec) {
    int i;

    for (i = 0; i < MAX_EVENTS; i++) {
        Event *e = &events[i];

        if (e->open && e->enabled && e->desc == desc && e->spec == spec) {
            if (e->mode == EvMdINTR && e->func != NULL) {
                /* the BIOS discards a handler's result; the game's one handler (vsync_handler) is void,
                 * cast to OpenEvent's type by the game: call it as what it is (UBSan's function check) */
                ((void (*)(void))e->func)();
            } else {
                e->fired = 1;
            }
        }
    }
}

int port_events_vblank(void) {
    int n = port_timing_handler_runs(); /* the PS1 sometimes misses one (port/sdk/timing.c) */
    int i;

    for (i = 0; i < n; i++) {
        port_event_deliver(RCntCNT3, EvSpINT);
    }
    return n;
}

long SetRCnt(unsigned long spec, unsigned short target, long mode) {
    (void)spec, (void)target, (void)mode;
    return 1;
}

long StartRCnt(unsigned long spec) {
    (void)spec;
    return 1;
}

int EnterCriticalSection(void) {
    return 1;
}

void ExitCriticalSection(void) {}

/* save states (port/include/port/savestate.h) */
void port_api_state(PortStateIo *io) {
    PORT_STATE(io, events);
}

/* LIBSN's PCDRV files (LIBSN.H): no host to open them on */
int PCopen(char *name, int flags, int perms) {
    (void)name, (void)flags, (void)perms;
    return -1;
}

int PCread(int fd, char *buf, int len) {
    (void)fd, (void)buf, (void)len;
    return -1;
}

int PCclose(int fd) {
    (void)fd;
    return -1;
}
