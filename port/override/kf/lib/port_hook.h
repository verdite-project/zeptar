/*
 * The port's version of the decomp's kf/lib/port_hook.h (searched first; the guard is the
 * decomp's): KF_PORT_HOOK(name, args...) calls port_hook_<name>(args), declared in
 * port/include/port/render_hooks.h (the renderer's), port/include/port/controls.h (the input hooks,
 * player_update_look and menu_page_flip), port/include/port/gameplay.h (examine_object, menu_load, the auto key,
 * void_hall_loaded/back, use_item_listed) and
 * port/include/port/stats.h (menu_focus, ground_item_held/released, the extended stats; the PORT_FOCUS_* names the
 * decomp passes are defined there). Retail expands it to nothing. The GNU `args...` spelling is
 * the decomp's (its retail preprocessors predate C99's __VA_ARGS__); a call with only the name
 * passes no arguments.
 */
#ifndef KF_PORT_HOOK_H
#define KF_PORT_HOOK_H

#include <port/controls.h>
#include <port/gameplay.h>
#include <port/render_hooks.h>
#include <port/stats.h>

#define KF_PORT_HOOK(name, args...) port_hook_##name(args)

#endif
