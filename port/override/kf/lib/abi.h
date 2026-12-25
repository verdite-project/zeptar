/*
 * The port's version of the decomp's kf/lib/abi.h (searched first; the guard
 * is the decomp's): what the PS1's calling convention and 32-bit pointers
 * decided, done the host's way.
 */
#ifndef KF_ABI_H
#define KF_ABI_H

/*
 * The arguments after the last named one: retail reads them as an array of
 * 32-bit argument words over the stack. Here they are read with va_arg as
 * pointer-sized words, KF_VARARGS_MAX of them whatever the caller passed (the
 * words past the last one read the caller's stack and are never used): an int
 * argument is the low half of its word, a pointer the whole word.
 */
#define KF_VARARGS_MAX 8
#define KF_VARARGS(args, last)                                                                  \
    __typeof__(sizeof(0)) args[KF_VARARGS_MAX];                                                \
    do {                                                                                        \
        __builtin_va_list kf_va_;                                                               \
        int kf_va_i_;                                                                           \
                                                                                                \
        __builtin_va_start(kf_va_, last);                                                       \
        args[0] = (__typeof__(sizeof(0)))(last);                                                \
        for (kf_va_i_ = 1; kf_va_i_ < KF_VARARGS_MAX; kf_va_i_++) {                             \
            args[kf_va_i_] = __builtin_va_arg(kf_va_, __typeof__(sizeof(0)));                   \
        }                                                                                       \
        __builtin_va_end(kf_va_);                                                               \
    } while (0)
#define KF_VARARG(args, n) ((int)(args)[n])
#define KF_VARARG_PTR(type, args, n) ((type)(args)[n])

/* an integer that holds an address: pointer-sized */
#define KF_ADDR __typeof__(sizeof(0))

/* a pointer returned as an int that callers test against zero: whether it is set */
#define KF_PTR_RESULT(p) ((p) != 0)

/* the value retail leaves in v0 by falling off the end: returned */
#define KF_RETURN_LEFT_IN_V0(call) return (call)

/* a pointer retail reads through even when NULL (kernel RAM at address 0 on the PS1, the value
 * unused): a zeroed block instead (port/platform/memory.c) */
extern const unsigned char port_null_page[64];
#define KF_NULL_READ(p) ((p) != 0 ? (p) : (__typeof__(p))(void *)port_null_page)

/* a pointer that may be a small number (VS.EXE's effect_spawn, whose rotation is the bytes at address 1 for some
 * attacks): the PS1's own bytes there, copied where they are aligned (port/platform/memory.c) */
const void *port_low_read(__typeof__(sizeof(0)) address);
#define KF_LOW_READ(p) ((KF_ADDR)(p) >= 0x1000 ? (p) : (__typeof__(p))port_low_read((KF_ADDR)(p)))

/* a loop that spins until the controller or CD interrupt sets what it polls: there are no interrupts
 * here, so each pass is one vertical blank (port/sdk/etc.c) */
void port_busy_wait(void);
#define KF_BUSY_WAIT() port_busy_wait()

/* a variable retail reaches by its PS1 address (END.EXE's staff_roll_word, 0x8002fd7c): by name */
#define KF_FIXED_ADDRESS(type, address, name) (&(name))

/* a row retail reads past a table's end (END.EXE's staff_page_frames[7]: on the PS1 the next 8 bytes
 * of .data, LIBCD's register pointers): the port defines it, so the staff roll ends as on the PS1 */
#define KF_PAST_END_ROW(a, b) , { a, b }

/* a display buffer index retail lets leave 0..1 (loading_screen_show before the first gfx_flip, frame
 * 255: draw[255] and draw[-254]): kept in range (decomp PR #25; used once the pin moves to it) */
#define KF_DRAW_INDEX(i) ((i) & 1)

/* a record retail indexes outside its table and reads (menu_equip_info_draw_slots: an empty hand's item type,
 * types[0xffff], on the PS1 a zero byte of RAM's mirror; vis_collect_sources: the cell masks of a position outside
 * the map): a zeroed record (at most 64-byte records) */
#define KF_PAST_END_RECORD(table, i, n) \
    (*((unsigned)(i) < (unsigned)(n) ? &(table)[i] : (__typeof__(&(table)[0]))(void *)port_null_page))

/* an element retail stores to without checking its index (the kind bit of a creature of no kind, the sound of voice
 * -1, a full visible list, the card list's eighth row): outside the table, one that nothing uses (port/platform/
 * memory.c; at most 64-byte elements) */
extern unsigned char port_unused_store[64];
#define KF_UNCHECKED_STORE(table, i, n) \
    (*((unsigned)(i) < (unsigned)(n) ? &(table)[i] : (__typeof__(&(table)[0]))(void *)port_unused_store))

/* a list retail lets grow past its room (a card's save files, the visible list): cut to it */
#define KF_LIST_ROOM(count, n)                                                                  \
    do {                                                                                        \
        if ((count) > (n)) {                                                                    \
            (count) = (n);                                                                      \
        }                                                                                       \
    } while (0)

/* an index read from a memory card file, which retail trusts (a save's number and area): `other` when it is not one */
#define KF_CARD_INDEX(i, n, other) ((unsigned)(i) < (unsigned)(n) ? (i) : (other))

/* the address of a record retail forms past its table's end and never reads through (effects_run's
 * effects.def for the effect kinds from 176 up: on the PS1 inside effects.slots, which are laid out
 * differently here): a record nothing may read, poisoned in the ASan builds (port/platform/memory.c;
 * at most 64-byte records) */
extern unsigned char port_unread_record[64];
#define KF_PAST_END_ADDRESS(table, i, n) \
    ((unsigned)(i) < (unsigned)(n) ? &(table)[i] : (__typeof__(&(table)[0]))(void *)port_unread_record)

/* a pointer in a stack record retail never sets and then writes through (anim_node_command's scratch node:
 * its record's relative_set and parent, for a command whose key has no node; on the PS1 wherever the stack's
 * leftover word points): a record of the function's own that nothing reads */
#define KF_UNSET_POINTER(p)                                                                     \
    do {                                                                                        \
        static __typeof__(*(p)) kf_unset_sink_;                                                 \
        (p) = &kf_unset_sink_;                                                                  \
    } while (0)

/* a pointer retail turns into a 32-bit integer (an OT link's low 24 bits, a seed, an ignored argument, an
 * offset kept in a pointer field): narrowed through an address-sized integer */
#define KF_PTR_INT(type, p) ((type)(KF_ADDR)(p))

/* the end of a non-void function retail leaves without a return (the value v0 held, which no caller uses): 0 */
#define KF_END_WITHOUT_RETURN() return 0

/* va_start only to give `last` a home slot retail reads back (player_fire_magic_shot's kind): the address taken,
 * nothing read from the arguments after it */
#define KF_HOME_SLOT(ap, last) ((void)&(ap), (void)&(last))

#endif
