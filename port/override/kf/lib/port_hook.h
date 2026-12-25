/*
 * The port's version of the decomp's kf/lib/port_hook.h (searched first; the guard is the
 * decomp's): KF_PORT_HOOK(name, args...) calls port_hook_<name>(args), declared in
 * port/include/port/render_hooks.h (the renderer's), port/include/port/controls.h (the input hooks,
 * player_update_look, player_turn_speed, player_look_speed, player_walk_velocity and menu_page_flip), port/include/port/gameplay.h (examine_object, menu_load, the auto key,
 * void_hall_loaded/back, use_item_listed, creature_model_wait) and
 * port/include/port/script_hooks.h (the mods': player_hurt, creature_*, item_used, item_picked_up, magic_cast),
 * port/include/port/area_room.h (creatures_load, objects_load, ground_items_load, creature_bank*, area_kept, area_restored),
 * port/include/port/book.h (book_listed, book_text),
 * port/include/port/item_hooks.h (archive_opened, use_item_picture, save_packed, save_unpacked),
 * port/include/port/magic_hooks.h (magic_loaded, magic_shot*, effect_spawned, effects_ran, magic_listed, magic_grid, magic_words),
 * port/include/port/new_game.h (start_given),
 * port/include/port/stats.h (menu_focus, ground_item_held/released, the extended stats; the PORT_FOCUS_* names the
 * decomp passes are defined there). Retail expands it to nothing. The GNU `args...` spelling is
 * the decomp's (its retail preprocessors predate C99's __VA_ARGS__); a call with only the name
 * passes no arguments.
 *
 * KF_PORT_TAKE_OVER(name, args...) (the decomp's take-over points) calls port_take_over_<name>(&result, args) and,
 * when that reports it took over, returns its result from the function at once: card_screen, at the top of
 * card_screen_run, is the port's load and save screens (port/include/port/saves.h, game/st_saves.c);
 * vs_card_choose, vs_card_overwrite and vs_card_check are the same for VS.EXE's card screen (game/units/vs/vs_saves.c).
 *
 * KF_PORT_SKIP(name, args...), at the top of a void function, returns at once when port_skip_<name>(args) is not 0:
 * model_offset_textures (game/st_mods.c). creature_examined (game/st_scripts.c) is within one, with nothing after it.
 */
#ifndef KF_PORT_HOOK_H
#define KF_PORT_HOOK_H

#include <port/area_room.h>
#include <port/book.h>
#include <port/controls.h>
#include <port/gameplay.h>
#include <port/item_hooks.h>
#include <port/magic_hooks.h>
#include <port/new_game.h>
#include <port/player_moves.h>
#include <port/screen_pictures.h>
#include <port/render_hooks.h>
#include <port/saves.h>
#include <port/script_hooks.h>
#include <port/stats.h>
#include <port/versus.h>

#define KF_PORT_HOOK(name, args...) port_hook_##name(args)
#define KF_PORT_TAKE_OVER(name, args...)                                                                               \
    do {                                                                                                               \
        int port_take_over_result_;                                                                                    \
        if (port_take_over_##name(&port_take_over_result_, ##args)) {                                                  \
            return port_take_over_result_;                                                                             \
        }                                                                                                              \
    } while (0)
#define KF_PORT_SKIP(name, args...)                                                                                    \
    do {                                                                                                               \
        if (port_skip_##name(args)) {                                                                                  \
            return;                                                                                                    \
        }                                                                                                              \
    } while (0)

#endif
