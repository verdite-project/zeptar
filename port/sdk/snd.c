/*
 * LIBSND and LIBSPU: Psy-Q 4.2's voice manager as retail ST.EXE links it, written from its
 * machine code (docs/AUDIO.md), over the SPU of port/spu.
 *
 * As in retail, SsUtKeyOn and the other Ss* calls only change libsnd's RAM: they pick a voice and
 * fill a shadow of its registers, and set pending key-on and key-off masks. The registers reach
 * the SPU in _SsVmFlush, which LIBSND's tick runs once per vertical blank (SsStart/SsStart2 install
 * it as a VSyncCallback; here port_snd_vblank, called from port_vblank). A voice is free for
 * libsnd when its key state is 0 and the envelope it read at the last flush is 0; the game's own
 * test (SpuGetAllKeysStatus) reads LIBSPU's key-status word, which only the flush changes, and the
 * live envelope.
 *
 * What the game observes and the M0 comparison depends on is kept: the bank slot
 * SsVabOpenHeadSticky picks, SsVabTransBodyPartly's -2 until the body is all sent, SsUtKeyOn's
 * voice (now the voice retail's allocator picks).
 *
 * Not implemented: the sequencer (SEQ/SEP; no program of the game opens one), noise tones (VAG
 * 255; logged), reverb presets other than types 0, 3 and 4 (the game uses 4).
 */
#include <LIBSND.H>
#include <LIBSPU.H>
#include <MEMORY.H>
#include <audio.h>
#include <port/host.h>
#include <port/overlays.h>
#include <port/stubs.h>
#include <port/savestate.h>
#include <port/gameplay.h>
#include <spu.h>

typedef unsigned char u8;
typedef signed char s8;
typedef unsigned short u16;
typedef short s16;
typedef unsigned int u32;
typedef int s32;

#define VOICES 24
#define VABS 16

/* _svm_voice[]: libsnd's record of each voice (the fields Shadow Tower's calls use) */
typedef struct {
    s16 vag; /* the VAG number playing (255 noise) */
    u16 age; /* allocations since this voice was taken (0 newest) */
    u16 pitch;
    u16 envx; /* the envelope as the last flush read it; 0x7fff from allocation to the next flush */
    s16 note;
    s16 seq_sep; /* 33: keyed by SsUtKeyOn */
    s16 prog_index;
    s16 prog;
    s16 tone;
    s16 vab;
    s16 prio;
    s8 keystate; /* 0 off, 1 keyed on, 2 noise */
} SvmVoice;

/* _svm_cur: the note being keyed on */
static struct {
    u8 tones, vab, note, fine, vol, pan, prog, prog_index, pmvol, pmpan, tone, tvol, tpan, tprior, center, shift,
        min, max, mode;
    s16 seq_sep, vag, voice;
} cur;

static struct {
    SvmVoice voice[VOICES];
    u16 sreg[VOICES][8]; /* volL volR pitch start(>>3) adsr1 adsr2 */
    u8 sreg_dirty[VOICES];
    u32 okon, okof, rev, noise; /* 24-bit voice masks */
    u32 env_hist[16];
    int env_hist_idx;
    u8 max_voice;
    u16 damper;
    s16 max_programs;
    /* VABs */
    u8 vab_used[VABS + 1]; /* 0 free, 2 header open, 1 ready (16 is read, never set, as in retail) */
    u8 *vab_vh[VABS], *vab_pg[VABS], *vab_tn[VABS];
    u32 vab_total[VABS], vab_start[VABS];
    u8 *svm_pg, *svm_tn, *svm_vh;
    u32 tbp_remain;
    s16 tbp_vab;
    /* LIBSPU */
    u32 keystat; /* _spu_keystat */
    int transfer_busy; /* !_spu_transfer_idle */
    u32 transfer_addr; /* bytes */
    u16 rev_startaddr; /* >> 3 */
    int rev_mode;
    int rev_flag;
    /* the tick */
    int tick_code, tick_manual, tick_on;
    /* the trace */
    unsigned int trace_frames;
} snd = { .tbp_vab = -1, .max_voice = 24, .max_programs = 128, .tick_code = 60, .tick_manual = 1 };

/* (port_snd_key_on_flushed) the flush leaves the voices' Mute Footsteps tags alone; the host's, not in snd (saved) */
static int untagged;
/* the player's steps left out of the output this run, logged at the end (the tests) */
static unsigned int footsteps_silenced;

void port_snd_footsteps_report(void) {
    if (footsteps_silenced > 0) {
        port_log("[snd] Mute Footsteps: %u of the player's steps not heard\n", footsteps_silenced);
    }
}

/* ---- the SPU, through LIBSPU's register writes ------------------------------------------------ */

static void reg_w(u32 offset, u16 value) {
    spu_write(offset, value);
}

static u16 reg_r(u32 offset) {
    return spu_read(offset);
}

static void spu_set_key(int on, u32 bits) {
    bits &= 0xffffff;
    if (on) {
        reg_w(SPU_KON, (u16)bits);
        reg_w(SPU_KON + 2, (u16)(bits >> 16));
        snd.keystat |= bits;
    } else {
        reg_w(SPU_KOFF, (u16)bits);
        reg_w(SPU_KOFF + 2, (u16)(bits >> 16));
        snd.keystat &= ~bits;
    }
}

static void spu_cnt_bit(u16 bit, int on) {
    u16 cnt = reg_r(SPU_CNT);

    reg_w(SPU_CNT, on ? (u16)(cnt | bit) : (u16)(cnt & ~bit));
}

/* ---- the SPU malloc of SsVabOpenHead (SpuInitMalloc(32, ...): one region from 0x1010) ------------ */

#define SPU_BLOCKS 32
static struct {
    u32 addr, size;
    int used;
} blocks[SPU_BLOCKS];
static int block_count;

static void spu_malloc_init(void) {
    block_count = 1;
    blocks[0].addr = 0x1010;
    blocks[0].size = SPU_RAM_SIZE - 0x1010;
    blocks[0].used = 0;
}

static s32 spu_malloc(u32 size) {
    int i;

    if (size & ~7u) {
        size += 7;
    }
    size &= ~7u;
    for (i = 0; i < block_count; i++) {
        if (!blocks[i].used && blocks[i].size >= size) {
            if (blocks[i].size > size && block_count < SPU_BLOCKS) {
                int j;

                for (j = block_count; j > i + 1; j--) {
                    blocks[j] = blocks[j - 1];
                }
                block_count++;
                blocks[i + 1].addr = blocks[i].addr + size;
                blocks[i + 1].size = blocks[i].size - size;
                blocks[i + 1].used = 0;
                blocks[i].size = size;
            }
            blocks[i].used = 1;
            return (s32)blocks[i].addr;
        }
    }
    return -1;
}

/* SpuFree, then the garbage collection (free neighbours merged) */
static void spu_free(u32 addr) {
    int i, j;

    for (i = 0; i < block_count; i++) {
        if (blocks[i].used && blocks[i].addr == addr) {
            blocks[i].used = 0;
            break;
        }
    }
    for (i = 0; i + 1 < block_count;) {
        if (!blocks[i].used && !blocks[i + 1].used) {
            blocks[i].size += blocks[i + 1].size;
            for (j = i + 1; j + 1 < block_count; j++) {
                blocks[j] = blocks[j + 1];
            }
            block_count--;
        } else {
            i++;
        }
    }
}

/* ---- the trace (--spu-trace; tools/state-compare/spu_trace.lua writes the same lines) ---------- */

/* each line: the vblank, the main-loop frames entered so far, then the event */
#define TRACE(...)                                                                   \
    do {                                                                             \
        if (audio_trace_enabled()) {                                                 \
            audio_trace("%u %u ", port_vblank_count, port_frame_hook_calls);         \
            audio_trace(__VA_ARGS__);                                                \
        }                                                                            \
    } while (0)

/* ---- the voice manager ------------------------------------------------------------------------ */

static u16 rd16(const u8 *p) {
    return (u16)(p[0] | p[1] << 8);
}

static void wr16(u8 *p, u16 v) {
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
}

/* _SsVmKeyOffNow */
static void key_off_now(int v) {
    u32 bit = 1u << v;

    snd.voice[v].keystate = 0;
    snd.voice[v].pitch = 0;
    snd.voice[v].vag = 0;
    snd.okof |= bit;
    snd.okon &= ~snd.okof;
}

/* _SsVmFlush: the only place libsnd's voice state reaches the SPU */
static void vm_flush(void) {
    u32 m = 0xffffffff;
    int v, i;

    snd.env_hist_idx = (snd.env_hist_idx + 1) & 15;
    snd.env_hist[snd.env_hist_idx] = 0;
    for (v = 0; v < snd.max_voice; v++) {
        snd.voice[v].envx = reg_r(v * 16 + SPU_V_ENVX);
        if (snd.voice[v].envx == 0) {
            snd.env_hist[snd.env_hist_idx] |= 1u << v;
        }
    }
    /* a voice silent through history slots 0..14 (retail never looks at slot 15) is released */
    for (i = 0; i < 15; i++) {
        m &= snd.env_hist[i];
    }
    for (v = 0; v < snd.max_voice; v++) {
        if (m & (1u << v)) {
            snd.voice[v].keystate = 0;
        }
    }
    snd.okon &= ~snd.okof;
    for (v = 0; v < VOICES; v++) {
        u8 d = snd.sreg_dirty[v];
        const u16 *r = snd.sreg[v];

        if (d & 0x01) {
            reg_w(v * 16 + SPU_V_VOLL, r[0] & 0x7fff);
            reg_w(v * 16 + SPU_V_VOLR, r[1] & 0x7fff);
        }
        if (d & 0x04) {
            reg_w(v * 16 + SPU_V_PITCH, r[2]);
        }
        if (d & 0x08) {
            reg_w(v * 16 + SPU_V_START, r[3]);
        }
        if (d & 0x10) {
            reg_w(v * 16 + SPU_V_ADSR1, r[4]);
            reg_w(v * 16 + SPU_V_ADSR2, r[5]);
        }
        snd.sreg_dirty[v] = 0;
    }
    if (audio_trace_enabled()) {
        if (snd.okof) {
            TRACE("O %06x\n", snd.okof);
        }
        for (v = 0; v < VOICES; v++) {
            if (snd.okon & (1u << v)) {
                const u16 *r = snd.sreg[v];

                TRACE("K %d %04x %04x %04x %04x %04x %04x\n", v, r[2], r[0] & 0x7fff, r[1] & 0x7fff, r[3], r[4], r[5]);
            }
        }
    }
    spu_set_key(0, snd.okof);
    spu_set_key(1, snd.okon);
    if (snd.okon != 0 && !untagged) {
        /* Mute Footsteps: each voice keyed on is heard, or not when it is one of the player's steps
         * (game/st_footsteps.c); the SPU runs it either way */
        u32 silenced = spu_voices_silenced();

        for (v = 0; v < VOICES; v++) {
            if (!(snd.okon & (1u << v))) {
                continue;
            }
            if (st_voice_is_muted_footstep(v)) {
                silenced |= 1u << v;
                footsteps_silenced++;
            } else {
                silenced &= ~(1u << v);
            }
        }
        spu_set_voices_silenced(silenced);
    }
    reg_w(SPU_EON, (u16)snd.rev);
    reg_w(SPU_EON + 2, (u16)((snd.rev >> 16) & 0xff));
    reg_w(SPU_NON, (u16)snd.noise);
    reg_w(SPU_NON + 2, (u16)((snd.noise >> 16) & 0xff));
    snd.okof = snd.okon = snd.noise = 0;
}

/* _SsVmVSetUp */
static int vm_vsetup(s16 vab, s16 prog) {
    if ((u16)vab >= VABS || snd.vab_used[vab] != 1 || prog >= snd.max_programs) {
        return -1;
    }
    cur.vab = (u8)vab;
    cur.prog = (u8)prog;
    snd.svm_vh = snd.vab_vh[vab];
    snd.svm_tn = snd.vab_tn[vab];
    snd.svm_pg = snd.vab_pg[vab];
    cur.prog_index = snd.svm_pg[prog * 16 + 8];
    return 0;
}

static const u8 *cur_tone(void) {
    return snd.svm_tn + (s16)((s8)cur.tone + (s8)cur.prog_index * 16) * 32;
}

/* _SsVmAlloc: the first free voice, else steal by priority, envelope and age; max_voice: none */
static int vm_alloc(void) {
    int result = 99, cand = 99, n_cand = 0;
    u16 best_prio = (u16)(s8)cur.tprior;
    u16 best_env = 0xffff;
    s32 best_age = 0;
    int i;

    for (i = 0; i < snd.max_voice; i++) {
        const SvmVoice *v = &snd.voice[i];
        s16 p;

        if (v->keystate == 0 && v->envx == 0) {
            result = i;
            break;
        }
        p = v->prio;
        if ((s32)p < (s32)best_prio) {
            best_prio = (u16)p;
            cand = i;
            best_env = v->envx;
            best_age = v->age;
            n_cand = 1;
        } else if ((u16)p == best_prio) {
            n_cand++;
            if (v->envx < best_env) {
                best_age = v->age;
                best_env = v->envx;
                cand = i;
            } else if (v->envx == best_env && best_age < (s16)v->age) {
                best_age = v->age;
                cand = i;
            }
        }
    }
    if (result == 99) {
        result = n_cand == 0 ? snd.max_voice : cand;
    }
    if (result < snd.max_voice) {
        for (i = 0; i < snd.max_voice; i++) {
            snd.voice[i].age++;
        }
        snd.voice[result].age = 0;
        snd.voice[result].prio = (s8)cur.tprior;
    }
    return result & 0xff;
}

/* _SsVmDoAllocate: the voice's start address and ADSR */
static void vm_do_allocate(void) {
    int v = cur.voice;
    const u8 *tn = cur_tone();
    int e = ((s16)cur.vag - 1) / 2;
    int i;

    snd.voice[v].envx = 0x7fff;
    for (i = 0; i < 16; i++) {
        snd.env_hist[i] &= ~(1u << v);
    }
    snd.sreg[v][3] = rd16(snd.svm_pg + e * 16 + ((cur.vag & 1) ? 12 : 14));
    snd.sreg_dirty[v] |= 0x08;
    snd.sreg[v][4] = rd16(tn + 16);
    snd.sreg[v][5] = (u16)(rd16(tn + 18) + snd.damper);
    snd.sreg_dirty[v] |= 0x30;
}

/* libsnd's pitch table: exactly floor(4096 * 2^(i / 192)), i = 0..192 */
static u16 ptable(int i) {
    static u16 table[193];
    static int made;

    if (!made) {
        int k;

        for (k = 0; k <= 192; k++) {
            table[k] = (u16)__builtin_floor(4096.0 * __builtin_exp2(k / 192.0));
        }
        made = 1;
    }
    if (i < 0) {
        i = 0; /* retail reads outside its table here (notes far below the tone's centre) */
    } else if (i > 192) {
        i = 192;
    }
    return table[i];
}

static u16 pitch_of(int f, int note_minus_centre) {
    int carry = 0, col = f, n, oct, rem, sh;
    u32 p;

    if (f >= 16) {
        carry = 1;
        col = f - 16;
    }
    n = (s16)(carry + note_minus_centre);
    oct = n / 12;
    rem = n - oct * 12;
    p = ptable((s16)rem * 16 + (s16)col);
    sh = (s16)(oct - 5);
    if (sh > 0) {
        p <<= sh;
    } else if (sh < 0) {
        p = (u16)p >> -sh;
    }
    return (u16)p;
}

/* note2pitch2: the pitch of `note` + `fine` for the current tone (no clamp to 0x3fff, as retail) */
static u16 note2pitch2(u16 note, u16 fine) {
    const u8 *tn = cur_tone();

    return pitch_of(((int)fine + tn[5]) / 8, note + 60 - tn[4]);
}

unsigned short SsPitchFromNote(short note, short fine, unsigned char center, unsigned char shift) {
    return pitch_of((fine + shift) / 8, note - (center - 60));
}

/* _SsVmKeyOnNow: the voice's volumes and pitch, and its key-on */
static void vm_key_on_now(u16 pitch) {
    int v = cur.voice;
    u32 a, l, r, bit = 1u << v;
    const u8 pans[3] = { cur.tpan, cur.pmpan, cur.pan };
    int k;

    a = (u32)(((s32)(s8)cur.vol * (s32)(snd.svm_vh[24] * 16383)) / 16129);
    a = (u32)(a * (u32)(s32)(s8)cur.pmvol * (u32)(s32)(s8)cur.tvol) / 16129u;
    l = r = a;
    for (k = 0; k < 3; k++) {
        u32 p = pans[k];

        if (p < 64) {
            r = r * p / 63;
        } else {
            l = l * (127 - p) / 63;
        }
    }
    snd.sreg[v][2] = pitch;
    snd.sreg[v][0] = (u16)l;
    snd.sreg[v][1] = (u16)r;
    snd.sreg_dirty[v] |= 0x07;
    snd.voice[v].pitch = pitch;
    if (cur.mode & 4) {
        snd.rev |= bit;
    } else {
        snd.rev &= ~bit;
    }
    snd.noise &= ~bit;
    snd.okon |= bit;
    snd.okof &= ~snd.okon;
}

static short key_on(short vab, short prog, short tone, short note, short fine, short voll, short volr) {
    const u8 *pg, *tn;
    SvmVoice *V;
    int v;

    if (vm_vsetup(vab, prog) != 0) {
        return -1;
    }
    cur.seq_sep = 33;
    cur.note = (u8)note;
    cur.fine = (u8)fine;
    cur.tone = (u8)tone;
    if (voll == volr) {
        cur.pan = 64;
        cur.vol = (u8)voll;
    } else if (volr < voll) {
        cur.pan = (u8)((volr * 64) / voll);
        cur.vol = (u8)voll;
    } else {
        cur.pan = (u8)(127 - (voll * 64) / volr);
        cur.vol = (u8)volr;
    }
    pg = snd.svm_pg + prog * 16;
    cur.pmvol = pg[1];
    cur.pmpan = pg[4];
    cur.tones = pg[0];
    tn = cur_tone();
    cur.tprior = tn[0];
    cur.mode = tn[1];
    cur.tvol = tn[2];
    cur.tpan = tn[3];
    cur.center = tn[4];
    cur.shift = tn[5];
    cur.min = tn[6];
    cur.max = tn[7];
    cur.vag = (s16)rd16(tn + 22);
    if (cur.vag == 0) {
        return -1;
    }
    v = vm_alloc();
    if (v == snd.max_voice) {
        return -1;
    }
    cur.voice = (s16)v;
    V = &snd.voice[v];
    V->seq_sep = 33;
    V->vab = vab;
    V->prog = prog;
    V->prog_index = (s8)cur.prog_index;
    V->vag = cur.vag;
    V->note = note;
    V->keystate = 1;
    V->age = 0;
    V->tone = (s8)cur.tone;
    vm_do_allocate();
    if (cur.vag == 255) {
        port_log("[snd] a noise tone (VAG 255) is not implemented\n");
    } else {
        vm_key_on_now(note2pitch2((u16)note, (u16)fine));
    }
    return (short)v;
}

short SsUtKeyOn(short vab, short prog, short tone, short note, short fine, short voll, short volr) {
    short v;

    v = key_on(vab, prog, tone, note, fine, voll, volr);
    TRACE("U %d %d %d %d %d %d %d = %d\n", vab, prog, tone, note, fine, voll, volr, v);
    return v;
}

/* The player menu's sounds (port/include/port/menu_sounds.h, port/platform/menu_sound.c): SsUtKeyOn's key-on with
 * the flush the next vblank would run, so the voice plays at once. Only ever run between a save and a load of this
 * file's and the SPU's state: the game never sees it. */
short port_snd_key_on_flushed(short vab, short prog, short tone, short note, short voll, short volr) {
    short v = key_on(vab, prog, tone, note, 0, voll, volr);

    if (v >= 0) {
        untagged = 1; /* (the player menu's sound on a copy: heard, and the game's voices' tags kept) */
        vm_flush();
        untagged = 0;
    }
    return v;
}

/* The player menu's sounds where the game has not loaded its own (port/platform/menu_sound.c): libsnd and the SPU
 * started afresh (SsInit) and the bank opened at its SPU address and sent, as sound_bank_load would; the bank's id,
 * or -1. Only ever run between a save and a load of this file's and the SPU's state, as the key-on above. */
short port_snd_open_bank_alone(unsigned char *header, const unsigned char *body, unsigned long spu_addr) {
    short vab;

    SsInit();
    vab = SsVabOpenHeadSticky(header, -1, spu_addr);
    if (vab < 0) {
        return -1;
    }
    vab = SsVabTransBody((unsigned char *)body, vab);
    SsVabTransCompleted(1);
    return vab;
}

short SsUtKeyOff(short voice, short vab, short prog, short tone, short note) {
    TRACE("f %d %d %d %d %d\n", voice, vab, prog, tone, note);
    if ((u16)voice >= VOICES) {
        return -1;
    }
    /* retail keys the voice off whether or not vab/prog/tone/note match (they pick the noise path) */
    key_off_now(voice);
    return 0;
}

short SsUtKeyOffV(short voice) {
    TRACE("F %d\n", voice);
    if ((u16)voice >= VOICES) {
        return -1;
    }
    key_off_now(voice);
    return 0;
}

short SsUtSetVVol(short voice, short voll, short volr) {
    TRACE("W %d %d %d\n", voice, voll, volr);
    if ((u16)voice >= VOICES) {
        return -1;
    }
    snd.sreg[voice][1] = (u16)(s16)(volr * 129);
    snd.sreg[voice][0] = (u16)(s16)(voll * 129);
    snd.sreg_dirty[voice] |= 3;
    return 0;
}

short SsUtGetVVol(short voice, short *voll, short *volr) {
    u16 l, r;

    if ((u16)voice >= VOICES) {
        return -1;
    }
    l = reg_r(voice * 16 + SPU_V_VOLL);
    r = reg_r(voice * 16 + SPU_V_VOLR);
    l = l < 0x4000 ? l : (u16)(l - 0x8000);
    r = r < 0x4000 ? r : (u16)(r - 0x8000);
    *voll = (s16)((s16)l / 129);
    *volr = (s16)((s16)r / 129);
    return 0;
}

/* ---- LIBSPU's key status ---------------------------------------------------------------------- */

static char key_status(int v) {
    int on = (snd.keystat >> v) & 1;
    int env = reg_r(v * 16 + SPU_V_ENVX) != 0;

    return on ? (env ? SPU_ON : SPU_ON_ENV_OFF) : (env ? SPU_OFF_ENV_ON : SPU_OFF);
}

void SpuGetAllKeysStatus(char *status) {
    int v;

    for (v = 0; v < VOICES; v++) {
        status[v] = key_status(v);
    }
}

long SpuRGetAllKeysStatus(long min, long max, char *status) {
    long v;

    if (min < 0) {
        min = 0;
    }
    if (min >= VOICES) {
        return -3;
    }
    if (max >= VOICES) {
        max = VOICES - 1;
    }
    if (max < 0 || max < min) {
        return -3;
    }
    for (v = min; v <= max; v++) {
        status[v] = key_status((int)v);
    }
    return 0;
}

/* ---- init, the tick, global settings ------------------------------------------------------------ */

/* _SsVmInit */
static void vm_init(int n) {
    int v;

    snd.transfer_busy = 0;
    snd.damper = 0;
    spu_malloc_init();
    memset(snd.sreg, 0, sizeof(snd.sreg));
    memset(snd.sreg_dirty, 0, sizeof(snd.sreg_dirty));
    memset(snd.vab_used, 0, sizeof(snd.vab_used));
    snd.max_voice = (u8)((u32)n < VOICES ? n : VOICES);
    for (v = 0; v < snd.max_voice; v++) {
        SvmVoice *V = &snd.voice[v];

        memset(V, 0, sizeof(*V));
        V->vag = 255;
        V->age = 24;
        V->seq_sep = -1;
        V->tone = 255;
        reg_w(v * 16 + SPU_V_VOLL, 0);
        reg_w(v * 16 + SPU_V_VOLR, 0);
        reg_w(v * 16 + SPU_V_PITCH, 0x1000);
        reg_w(v * 16 + SPU_V_START, 0x1000 >> 3);
        reg_w(v * 16 + SPU_V_ADSR1, 0x80ff);
        reg_w(v * 16 + SPU_V_ADSR2, 0x4000);
        key_off_now(v);
    }
    snd.okon = 0;
    snd.okof &= 0xff0000; /* retail clears the low half of the pending key-offs, not the high */
    snd.rev = 0;
    snd.noise = 0;
    snd.max_programs = 128;
    vm_flush();
}

static void regs_w(u32 first, int count, u16 value) {
    int i;

    for (i = 0; i < count; i++) {
        reg_w(first + (u32)i * 2, value);
    }
}

/* SsInit: SpuInit (_spu_init's register sequence), then _SsInit */
void SsInit(void) {
    static const u8 silent_loop[16] = { 0x00, 0x07 }; /* a silent block that loops on itself */
    int v;

    spu_reset();
    /* _spu_init(0) */
    reg_w(SPU_CNT, 0);
    regs_w(SPU_MVOLL, 2, 0);
    reg_w(SPU_TRANSFER_CTRL, 4);
    regs_w(SPU_RVOLL, 2, 0);
    regs_w(SPU_KOFF, 2, 0xffff);
    regs_w(SPU_EON, 2, 0);
    regs_w(SPU_PMON, 2, 0);
    regs_w(SPU_NON, 2, 0);
    regs_w(SPU_CDVOLL, 4, 0);
    spu_dma_write(0x1000, silent_loop, sizeof(silent_loop));
    for (v = 0; v < VOICES; v++) {
        regs_w(v * 16, 2, 0);
        reg_w(v * 16 + SPU_V_PITCH, 0x3fff);
        reg_w(v * 16 + SPU_V_START, 0x200);
        regs_w(v * 16 + SPU_V_ADSR1, 2, 0);
    }
    reg_w(SPU_KON, 0xffff);
    reg_w(SPU_KON + 2, 0xff);
    reg_w(SPU_KOFF, 0xffff);
    reg_w(SPU_KOFF + 2, 0xff);
    reg_w(SPU_CNT, 0xc000);
    /* _SpuInit */
    snd.rev_startaddr = 0xfffe;
    reg_w(SPU_MBASE, 0xfffe);
    snd.rev_flag = 0;
    snd.rev_mode = 0;
    snd.keystat = 0;
    /* _SsInit: the registers directly */
    for (v = 0; v < VOICES; v++) {
        regs_w(v * 16, 2, 0);
        reg_w(v * 16 + SPU_V_PITCH, 0x1000);
        reg_w(v * 16 + SPU_V_START, 0x3000);
        reg_w(v * 16 + SPU_V_ADSR1, 0x00bf);
        reg_w(v * 16 + SPU_V_ADSR2, 0);
        reg_w(v * 16 + SPU_V_REPEAT, 0);
    }
    regs_w(SPU_MVOLL, 2, 0x3fff);
    regs_w(SPU_RVOLL, 2, 0);
    regs_w(SPU_KON, 2, 0);
    regs_w(SPU_KOFF, 2, 0);
    regs_w(SPU_PMON, 2, 0);
    regs_w(SPU_NON, 2, 0);
    regs_w(SPU_EON, 2, 0);
    vm_init(24);
    snd.tick_on = 0;
    snd.tbp_remain = 0;
    snd.tbp_vab = -1;
}

void SsQuit(void) {
    PORT_STUB();
}

void SsSetTickMode(long mode) {
    if (mode & 0x1000) {
        snd.tick_manual = 1;
        snd.tick_code = (int)(mode & 0xfff);
    } else {
        snd.tick_manual = 0;
        snd.tick_code = (int)mode;
    }
    if (snd.tick_code == 1) {
        snd.tick_code = 5; /* NTSC: SS_TICK60 is the vsync tick */
    }
}

/* _SsStart: the game's tick (SS_TICK60 on NTSC) runs once per vertical blank. The other rates
 * (timer 2 at 120 or 240 Hz, ...) are not used by the game; here they also tick per vblank. */
static void ss_start(void) {
    if (snd.tick_code == 0 || (snd.tick_manual && snd.tick_code != 5)) {
        return;
    }
    snd.tick_on = 1;
}

void SsStart(void) {
    ss_start();
}

void SsStart2(void) {
    ss_start();
}

void SsEnd(void) {
    snd.tick_on = 0;
}

void SsSetTableSize(char *table, short s_max, short t_max) {
    (void)table, (void)s_max, (void)t_max;
    PORT_STUB();
}

/* SsSeqCalledTbyT from the vblank interrupt: the flush (no sequence is ever open) */
void port_snd_vblank(void) {
    if (audio_trace_enabled() && port_frame_hook_calls != snd.trace_frames) {
        /* the main-loop frames entered in the vblank that just ended */
        audio_trace("%u %u FR\n", port_vblank_count - 1, port_frame_hook_calls);
        snd.trace_frames = port_frame_hook_calls;
    }
    if (snd.tick_on) {
        vm_flush();
    }
}

void SsSetMVol(short left, short right) {
    reg_w(SPU_MVOLL, (u16)(s16)(left * 129) & 0x7fff);
    reg_w(SPU_MVOLR, (u16)(s16)(right * 129) & 0x7fff);
}

void SsSetSerialAttr(char s_num, char attr, char mode) {
    if (s_num == 0) {
        spu_cnt_bit(attr == 0 ? 0x0001 : 0x0004, mode != 0); /* CD mix / CD reverb */
    } else if (s_num == 1) {
        spu_cnt_bit(attr == 0 ? 0x0002 : 0x0008, mode != 0); /* external mix / reverb */
    }
}

void SsSetSerialVol(char s_num, short voll, short volr) {
    if (voll >= 128) {
        voll = 127;
    }
    if (volr >= 128) {
        volr = 127;
    }
    if (s_num == 0) {
        reg_w(SPU_CDVOLL, (u16)(s16)(voll * 258));
        reg_w(SPU_CDVOLR, (u16)(s16)(volr * 258));
    } else if (s_num == 1) {
        reg_w(SPU_EXTVOLL, (u16)(s16)(voll * 258));
        reg_w(SPU_EXTVOLR, (u16)(s16)(volr * 258));
    }
}

/* ---- reverb ----------------------------------------------------------------------------------- */

/* the work-area start per type (>> 3), and the register presets of the types the game's programs
 * pick (psx-spx "SPU Reverb Examples"; the others are left at zero) */
static const u16 rev_start[10] = { 0xfffe, 0xfb28, 0xfc18, 0xf6f8, 0xf204, 0xea44, 0xe128, 0xcff8, 0xcff8, 0xf880 };
static const u16 rev_preset[10][32] = {
    [3] = { 0x00b1, 0x007f, 0x70f0, 0x4fa8, 0xbce0, 0x4510, 0xbef0, 0xb4c0, 0x5280, 0x4ec0, 0x0904, 0x076b, 0x0824,
            0x065f, 0x07a2, 0x0616, 0x076c, 0x05ed, 0x05ec, 0x042e, 0x050f, 0x0305, 0x0462, 0x02b7, 0x042f, 0x0265,
            0x0264, 0x01b2, 0x0100, 0x0080, 0x8000, 0x8000 },
    [4] = { 0x00e3, 0x00a9, 0x6f60, 0x4fa8, 0xbce0, 0x4510, 0xbef0, 0xa680, 0x5680, 0x52c0, 0x0dfb, 0x0b58, 0x0d09,
            0x0a3c, 0x0bd9, 0x0973, 0x0b59, 0x08da, 0x08d9, 0x05e9, 0x07ec, 0x04b0, 0x06ef, 0x03d2, 0x05ea, 0x031d,
            0x031c, 0x0238, 0x0154, 0x00aa, 0x8000, 0x8000 },
};

/* SpuSetReverbModeParam with the mode bit: a new type, whose depth starts at zero */
static void spu_set_reverb_mode(int mode, int clear) {
    int was_on = (reg_r(SPU_CNT) >> 7) & 1;
    int i;

    if (mode != 0 && mode != 3 && mode != 4) {
        port_log("[snd] reverb type %d has no preset here (only 0, 3 and 4)\n", mode);
    }
    snd.rev_mode = mode;
    snd.rev_startaddr = rev_start[mode];
    if (was_on) {
        spu_cnt_bit(0x80, 0);
    }
    regs_w(SPU_RVOLL, 2, 0);
    for (i = 0; i < 32; i++) {
        reg_w(SPU_REVERB + (u32)i * 2, rev_preset[mode][i]);
    }
    if (clear) {
        static const u8 zero[256];
        u32 a;

        for (a = (u32)snd.rev_startaddr << 3; a < SPU_RAM_SIZE; a += sizeof(zero)) {
            spu_dma_write(a, zero, a + sizeof(zero) <= SPU_RAM_SIZE ? sizeof(zero) : SPU_RAM_SIZE - a);
        }
    }
    reg_w(SPU_MBASE, snd.rev_startaddr);
    if (was_on) {
        spu_cnt_bit(0x80, 1);
    }
}

short SsUtSetReverbType(short type) {
    int neg = type < 0;
    int t = neg ? -type : type;

    if ((u16)t >= 10) {
        return -1;
    }
    spu_set_reverb_mode(t, neg);
    return (short)t;
}

void SsUtReverbOn(void) {
    snd.rev_flag = 1;
    spu_cnt_bit(0x80, 1);
}

void SsUtReverbOff(void) {
    snd.rev_flag = 0;
    spu_cnt_bit(0x80, 0);
}

void SsUtSetReverbDepth(short ldepth, short rdepth) {
    reg_w(SPU_RVOLL, (u16)((ldepth * 0x7fff) / 127));
    reg_w(SPU_RVOLR, (u16)((rdepth * 0x7fff) / 127));
}

/* ---- VABs ------------------------------------------------------------------------------------- */

/* _SsVabOpenHeadWithMode. Like retail it writes into the header it is given: each program's
 * tone-block index (ProgAtr.reserved1) and the VAGs' SPU addresses (ProgAtr.reserved2). */
static short vab_open_head(unsigned char *addr, short vabid, int sticky, u32 sbaddr) {
    u8 *pg, *tn, *szt;
    u32 size[256], total = 0, acc;
    int slot, ver, vs, ps, k, i;

    if (snd.transfer_busy) {
        return -1;
    }
    snd.transfer_busy = 1;
    if (vabid >= VABS) {
        snd.transfer_busy = 0;
        return -1;
    }
    if (vabid == -1) {
        for (slot = 0; slot < VABS && snd.vab_used[slot] != 0; slot++) {
        }
        if (slot == VABS) {
            snd.transfer_busy = 0;
            return -1;
        }
    } else {
        if (vabid < 0 || snd.vab_used[vabid] != 0) {
            snd.transfer_busy = 0;
            return -1;
        }
        slot = vabid;
    }
    snd.vab_used[slot] = 1;
    snd.vab_vh[slot] = addr;
    if ((rd16(addr + 1) | (u32)addr[3] << 16) != 0x564142) { /* 'pBAV' */
        goto fail;
    }
    ver = (int)(rd16(addr + 4) | (u32)rd16(addr + 6) << 16);
    snd.max_programs = (addr[0] == 'p' && ver >= 5) ? 128 : 64;
    ps = rd16(addr + 18);
    if (snd.max_programs < ps) {
        goto fail;
    }
    pg = addr + 32;
    snd.vab_pg[slot] = pg;
    for (k = 0, i = 0; i < snd.max_programs; i++) {
        wr16(pg + i * 16 + 8, (u16)k);
        wr16(pg + i * 16 + 10, 0);
        if (pg[i * 16] != 0) {
            k++;
        }
    }
    tn = pg + snd.max_programs * 16;
    snd.vab_tn[slot] = tn;
    szt = tn + ps * 512;
    vs = addr[22];
    for (i = 0; i <= vs && i < 256; i++) {
        size[i] = (u32)rd16(szt + i * 2) << (ver >= 5 ? 3 : 2);
        total += size[i];
    }
    if (!sticky) {
        s32 a = spu_malloc(total);

        if (a == -1) {
            goto fail;
        }
        sbaddr = (u32)a;
    }
    if (sbaddr + total > SPU_RAM_SIZE) {
        goto fail;
    }
    snd.vab_start[slot] = sbaddr;
    for (acc = 0, i = 0; i <= vs && i < 256; i++) {
        acc += size[i];
        wr16(pg + (i / 2) * 16 + ((i & 1) ? 14 : 12), (u16)((sbaddr + acc) >> 3));
    }
    snd.vab_total[slot] = total;
    snd.vab_used[slot] = 2;
    return (short)slot;
fail:
    snd.vab_used[slot] = 0;
    snd.transfer_busy = 0;
    return -1;
}

short SsVabOpenHead(unsigned char *addr, short vabid) {
    return vab_open_head(addr, vabid, 0, 0);
}

short SsVabOpenHeadSticky(unsigned char *addr, short vabid, unsigned long sbaddr) {
    return vab_open_head(addr, vabid, 1, (u32)sbaddr);
}

short SsVabTransBody(unsigned char *addr, short vabid) {
    if ((u16)vabid > VABS || snd.vab_used[vabid] != 2) {
        snd.transfer_busy = 0;
        return -1;
    }
    spu_dma_write(snd.vab_start[vabid], addr, snd.vab_total[vabid] < 0x7eff0 ? snd.vab_total[vabid] : 0x7eff0);
    snd.vab_used[vabid] = 1;
    return vabid;
}

/* bufsize bytes per call, -2 until the whole body is sent, then the bank is ready and the call
 * returns its id */
short SsVabTransBodyPartly(unsigned char *addr, unsigned long bufsize, short vabid) {
    u32 n;

    if ((u16)vabid > VABS || snd.vab_used[vabid] != 2) {
        snd.transfer_busy = 0;
        return -1;
    }
    if (snd.tbp_remain == 0) {
        snd.tbp_remain = snd.vab_total[vabid];
        snd.tbp_vab = vabid;
        snd.transfer_addr = snd.vab_start[vabid];
    }
    if (snd.tbp_vab != vabid) {
        snd.transfer_busy = 0;
        return -1;
    }
    n = (u32)bufsize < snd.tbp_remain ? (u32)bufsize : snd.tbp_remain;
    snd.transfer_busy = 1;
    spu_dma_write(snd.transfer_addr, addr, n);
    snd.transfer_addr += n;
    snd.tbp_remain -= n;
    if (snd.tbp_remain != 0) {
        return -2;
    }
    snd.tbp_vab = -1;
    snd.vab_used[vabid] = 1;
    return vabid;
}

/* the DMA is done at once: complete in either mode */
short SsVabTransCompleted(short immediate) {
    (void)immediate;
    snd.transfer_busy = 0;
    return 1;
}

void SsVabClose(short vabid) {
    if ((u16)vabid >= VABS || snd.vab_used[vabid] != 1) {
        return; /* retail leaves a bank whose body never loaded open */
    }
    spu_free(snd.vab_start[vabid]);
    snd.vab_used[vabid] = 0;
}

/* save states (port/include/port/savestate.h): libsnd's and LIBSPU's state (the VAB pointers point
 * into main RAM) and the SPU allocator; the SPU itself is port/spu's part */
void port_snd_state(PortStateIo *io) {
    PORT_STATE(io, cur);
    PORT_STATE(io, snd);
    PORT_STATE(io, blocks);
    PORT_STATE(io, block_count);
}
