/*
 * Stands in for the decomp's src/units/vs/rdata_bss_bounds.c (unit
 * vs.rdata_bss_bounds), whose words are link-time addresses of the PS1 image:
 * VS.EXE's bss end, where main starts the heap. Here VS.EXE's code and data
 * are the host program's, so the heap starts in the main-RAM arena
 * (port/include/port/memory.h) above where the program sat on the PS1, and
 * mem_alloc_checked's main-RAM test works on it as there.
 * game/st_programs.c calls port_vs_bounds_init (prefixed prg_vs_ like the rest
 * of VS.EXE) before VS.EXE's main.
 */
#include <kf/lib/types.h>
#include <port/memory.h>

/* VS.EXE's text, data and bss on the PS1: 0x80011000 up to past 0x80060000 */
#define PROGRAM_AREA_OFFSET 0x70000

u8 *heap_align_base;
u8 *heap_floor;
u8 *heap_base;

void port_vs_bounds_init(void) {
    heap_align_base = port_main_ram + PROGRAM_AREA_OFFSET;
    heap_floor = heap_align_base;
    heap_base = heap_align_base;
}
