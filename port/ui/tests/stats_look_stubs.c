/* What port/ui/stats_view.cpp needs of the game and the port, for test_stats_look.cpp: no game, nothing on screen. No
 * headers: only the names count here. */
#define STUB(name)                                                                                                     \
    void *name(void) {                                                                                                 \
        return 0;                                                                                                      \
    }

STUB(port_controls_binding)
STUB(port_items_limit)
STUB(port_magic_like)
STUB(port_magic_limit)
STUB(port_magic_of_ring)
STUB(port_stats_creature)
STUB(port_stats_focus_name)
STUB(port_stats_logging)
STUB(port_stats_option)
STUB(port_stats_toggled)
STUB(port_two_handed_note_enabled)
STUB(render_window_picture)
STUB(st_names_creature)
STUB(st_names_item)
STUB(st_names_item_description)
STUB(st_names_message)
STUB(st_names_ring_spells)
STUB(st_names_spell)
STUB(st_stats_read)
STUB(stats_damage_to_creature)
STUB(stats_derive)
STUB(stats_item_described)
STUB(stats_put)
STUB(stats_repair_cost)
STUB(stats_slot_for_category)
STUB(stats_weight_shown)
STUB(port_log)

unsigned int port_vblank_count;
unsigned short vram_store[1024 * 512];

/* a disc whose font is one full block for every character */
int st_names_font_glyph(int member, int c, unsigned short *out, int *w, int *h) {
    int i;
    (void)member;
    (void)c;
    for (i = 0; i < 8 * 12; i++) {
        out[i] = 0x7fff;
    }
    *w = 8;
    *h = 12;
    return 0;
}
