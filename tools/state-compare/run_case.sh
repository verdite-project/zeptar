#!/bin/bash
# One comparison: the retail game in PCSX-Redux and the port, the same schedule, then compare.py.
#
# usage: run_case.sh <schedule name> <frames> [full A:B] [--port-only]
#   schedule name: scripts/<name>.txt
#   frames:        main-loop frames to capture on both sides
#   full A:B:      also write every watched value of frames A..B (names the fields at a divergence)
#   --port-only:   reuse the last PCSX-Redux run (runs/r_<name>)
#
# Environment:
#   ST_PORT        the port's program, built with ST_STATE_COMPARE (default: ../../out/windows-clang-compare/
#                  shadowtower.exe, or out/linux-clang-compare/shadowtower)
#   ST_DISC        the retail disc's .cue for the port (default E:/roms/psx/Shadow Tower (USA).cue)
#   ST_WSL_DISTRO  the WSL distribution PCSX-Redux runs in, from Windows (default Decomp); empty: run
#                  run_redux.sh directly (Linux)
#   ST_STATES      the directory of the PCSX-Redux save states the schedules load (README.md)
#   ST_CARD        a memory card image (raw 128 KiB, kept outside the repo): both sides start
#                  from a copy of it in slot 1, slot 2 empty; the images are compared at the end
#   ST_SPEED       PCSX-Redux's speed limit (default 1, real time; 16: as fast as it runs)
#   ST_RAND_SEED   the BIOS rand() seed the port starts with (default 0: OpenBIOS)
#   ST_INPUT_DELAY vblanks added to the input mapping (default -1: state.lua presses a button in the
#                  vblank event, after that vblank's controller poll, so the game sees it a vblank later)
#   PYTHON         the Python 3 that runs compare.py (default: python3 or python, whichever runs)
#   ST_SPU_TRACE   1: also write the SPU event trace on both sides (spu.trace; spu_compare.py)
#   ST_TIMING      1 (default): replay the retail run's timing trace; 0: the port's own timing
#   ST_FRONTEND_ONLY 1: the schedule never reaches ST.EXE (s_end); compare only the front-end programs
#   ST_PORT_ARGS   more port options, after run_case.sh's own (--start end --until-program title, ...)
#   ST_VRAM_EVERY  both sides write the whole VRAM every Nth captured frame (tools/frame-compare);
#                  ST_VRAM_AT=vblank: at the vblank after the frame's capture
#   ST_FE_VRAM_EVERY both sides write the whole VRAM every Nth front-end frame; frontend_compare.py
#                  compares them (README.md, "Front-end programs")
#   ST_VRAM_FRAMES both sides write the whole VRAM at these schedule frames (F1,F2,...: a menu page's
#                  own loop, which no capture point reaches); frontend_compare.py compares them
set -u
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
name=$1; frames=$2; full=${3:-}; mode=${4:-}
[ "$full" = "--port-only" ] && { mode=--port-only; full=; }
schedule="$here/scripts/$name.txt"
r="$here/runs/r_$name"; p="$here/runs/p_$name"
: "${ST_PORT:=$( [ -x "$root/out/windows-clang-compare/shadowtower.exe" ] && echo "$root/out/windows-clang-compare/shadowtower.exe" || echo "$root/out/linux-clang-compare/shadowtower")}"
: "${ST_DISC:=E:/roms/psx/Shadow Tower (USA).cue}"
: "${ST_WSL_DISTRO=Decomp}"
: "${ST_RAND_SEED:=0}"
: "${ST_INPUT_DELAY:=-1}"
# a Python 3 that runs (on Linux under WSL, PATH can hold Windows' python shims)
py=${PYTHON:-}
if [ -z "$py" ]; then
    for c in python3 python; do "$c" -c '' 2>/dev/null && { py=$c; break; }; done
fi

if [ "$mode" != "--port-only" ]; then
    if [ -n "$ST_WSL_DISTRO" ]; then
        wsl_here=$(wsl.exe -d "$ST_WSL_DISTRO" -e wslpath -u "$(cygpath -w "$here")" | tr -d '\r')
        wsl_card=
        [ -n "${ST_CARD:-}" ] && wsl_card=$(wsl.exe -d "$ST_WSL_DISTRO" -e wslpath -u "$(cygpath -w "$ST_CARD")" | tr -d '\r')
        MSYS_NO_PATHCONV=1 wsl.exe -d "$ST_WSL_DISTRO" -e env ST_STATES="${ST_STATES:-}" ST_SPEED="${ST_SPEED:-1}" ST_SPU_TRACE="${ST_SPU_TRACE:-}" ST_REDUX_AUDIO="${ST_REDUX_AUDIO:-}" \
            ST_CARD="$wsl_card" ST_VRAM_EVERY="${ST_VRAM_EVERY:-}" ST_VRAM_AT="${ST_VRAM_AT:-}" \
            ST_FE_VRAM_EVERY="${ST_FE_VRAM_EVERY:-}" ST_VRAM_FRAMES="${ST_VRAM_FRAMES:-}" \
            bash "$wsl_here/run_redux.sh" "$wsl_here/runs/r_$name" "$wsl_here/scripts/$name.txt" "$frames" "$full"
    else
        "$here/run_redux.sh" "$r" "$schedule" "$frames" "$full"
    fi
fi
# one sync point per ST.EXE session (a game over starts another), comma-separated
sync=$(sed -n 's/^sync \([0-9]*\)$/\1/p' "$r/drive.log" | paste -sd, -)
if [ -z "$sync" ]; then
    # ST_FRONTEND_ONLY=1: a schedule that never reaches ST.EXE (s_end); ST_PORT_ARGS must end the port's
    # run (--until-program)
    [ "${ST_FRONTEND_ONLY:-0}" = 1 ] || { echo "the PCSX-Redux run never reached a main-loop frame ($r/drive.log)"; exit 1; }
    sync=0
fi

# the port stops at the frames PCSX-Redux captured (a schedule can quit early or end in a menu)
captured=$(grep -c '^F ' "$r/state.txt")
[ "$captured" -lt "$frames" ] && frames=$captured
rm -rf "$p"; mkdir -p "$p"
args=(--disc "$ST_DISC" --headless --no-audio --frames "$frames" --max-vblanks 200000 --rand-seed "$ST_RAND_SEED"
      --state-out "$p/state.txt" --input "$schedule" --input-sync "$sync" --input-delay "$ST_INPUT_DELAY"
      --fe-state-out "$p/fe" --movie-dump "$p/movie")
# the oracle (the M1 reference renderer) draws, by name: the native renderer is the default, and the comparison
# (VRAM, the frame dumps) is the oracle's
args+=(--renderer oracle)
# the port's gameplay conveniences off: retail has none (an interact at a door whose key is carried would unlock it
# in the port only; docs/GAMEPLAY.md)
args+=(--auto-key 0 --fast-menu-loads 0 --tick-rate 20)
# the front-end programs (README.md, "Front-end programs"): a schedule that starts from a save state
# (r_optxt_end: OPTXT.EXE's last frames) starts the port at ST.EXE; each front-end run syncs its
# input at its first frame (the `fe` lines of drive.log)
first_cmd=$(sed -En 's/^[[:space:]]*[0-9]+[[:space:]]+([a-z]+).*/\1/p' "$schedule" | head -1)
[ "$first_cmd" = load ] && args+=(--start st)
fe=$(sed -En 's/^fe [0-9]+ [a-z]+ ([0-9]+)$/\1/p' "$r/drive.log" | paste -sd, -)
[ -n "$fe" ] && args+=(--input-fe "$fe")
[ -n "$full" ] && args+=(--state-full "$full")
# the schedule's poke8 lines that write watched game state (a warp's destination), in the port's layout
pokes=$("$py" "$here/poke_map.py" "$schedule")
[ -n "$pokes" ] && args+=(--poke "$pokes")
# the PS1's vblank timing (README.md, "Timing replay"); ST_TIMING=0 runs the port on its own timing.
# With it the port's ST clock is the PS1's, so each session's input syncs at ST.EXE's start (the
# sync frame less the ST clock at the session's frame 0): presses made while it loads count too.
if [ "${ST_TIMING:-1}" = 1 ] && [ -s "$r/timing.txt" ]; then
    args+=(--timing "$r/timing.txt")
    st=$(sed -En 's/^sync ([0-9]+)$/\1/p;s/^frame [0-9]+: (session frame 0, )?ST clock ([0-9]+),.*/-\2/p' "$r/drive.log" |
         paste -d' ' - - | awk '{print $1 + $2}' | paste -sd, -)
    [ -n "$st" ] && args+=(--input-st "$st")
fi
# ST_CARD: both start from a copy of this memory card image (slot 1; slot 2 empty), compared at the end
if [ -n "${ST_CARD:-}" ]; then
    cp "$ST_CARD" "$p/card.mcd"
    args+=(--card "$p/card.mcd")
fi
# PCSX-Redux's SPU clock: 735 samples a vblank (its vblank is 1/60 s), not the PS1's 737.24. The game
# sees when a sound ends (the envelope LIBSND reads for its voice allocation, SpuGetAllKeysStatus), and
# a long sound ends a vblank later in PCSX-Redux (docs/AUDIO.md, "The oracle's SPU clock").
args+=(--spu-oracle-clock)
# ST_SPU_TRACE=1: the SPU event trace on both sides (spu_trace.lua; compare with spu_compare.py)
[ -n "${ST_SPU_TRACE:-}" ] && args+=(--spu-trace "$p/spu.trace")
# ST_VRAM_EVERY: both sides write the whole VRAM every Nth captured frame (tools/frame-compare)
if [ -n "${ST_VRAM_EVERY:-}" ]; then
    mkdir -p "$p/vram"
    args+=(--vram-out "$p/vram" --vram-every "$ST_VRAM_EVERY")
    [ "${ST_VRAM_AT:-}" = vblank ] && args+=(--vram-at-vblank)
fi
# ST_FE_VRAM_EVERY: both sides write the whole VRAM every Nth front-end frame (frontend_compare.py)
if [ -n "${ST_FE_VRAM_EVERY:-}" ]; then
    mkdir -p "$p/vram"
    args+=(--fe-vram-out "$p/vram" --fe-vram-every "$ST_FE_VRAM_EVERY")
fi
# ST_VRAM_FRAMES: and at these schedule frames
if [ -n "${ST_VRAM_FRAMES:-}" ]; then
    mkdir -p "$p/vram"
    args+=(--vram-frames "$ST_VRAM_FRAMES" --vram-frames-out "$p/vram")
fi
# ST_PORT_ARGS: more port options (--timing-log, ...)
# shellcheck disable=SC2086
"$ST_PORT" "${args[@]}" ${ST_PORT_ARGS:-} > "$p/stdout.log" 2>&1
if [ -n "${ST_CARD:-}" ]; then
    cmp -s "$r/home/.config/pcsx-redux/memcard1.mcd" "$p/card.mcd" && echo "card: the images are identical" ||
        echo "card: the images differ in $(cmp -l "$r/home/.config/pcsx-redux/memcard1.mcd" "$p/card.mcd" | wc -l) bytes (cmp -l $r/home/.config/pcsx-redux/memcard1.mcd $p/card.mcd; OpenBIOS's _card_clear leaves 2 in frame 63, README.md)"
fi
echo "port: $(grep '\[port\] exit' "$p/stdout.log")"
if [ "${ST_FRONTEND_ONLY:-0}" = 1 ]; then
    code=0
else
    "$py" "$here/compare.py" "$r/state.txt" "$p/state.txt" --frames "$frames"
    code=$?
fi
# the front-end programs' frames and the movies' MDEC output (reported, not part of the exit code)
"$py" "$here/frontend_compare.py" "$r" "$p"
exit $code
