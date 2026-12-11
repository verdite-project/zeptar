# tools/draw-census

Counts what the game draws, per draw site, from the comparison build. It was written for the M2 plan
([docs/M2_RENDERER_PLAN.md](../../docs/M2_RENDERER_PLAN.md)), and it is the gate for deleting
`port/gpu`: until then it shows which sites still reach the M1 reference renderer.

## How it works

`port/platform/draw_census.c` is on when `ST_DRAW_CENSUS=FILE` is set. It is compiled only into the
comparison build (`-DST_STATE_COMPARE=ON`). That build compiles ST.EXE's units with
`-finstrument-functions`, so the census gets every game call and return:

- It keeps a shadow of the game's call stack.
- At every call and return it samples the packet allocator's cursor (`game/st_draw_census_cursor.c`):
  `world_state.packet->cur`, or, inside `world_draw`, `model_draw` and
  `player_draw_equipment_model`, the scratchpad's `sp->prim` that their face writers advance.
- It also samples at the start of every OT walk and every `DrawPrim`, so primitives the caller
  allocated just before those calls are counted (LIBGPU itself is not instrumented).
- The words the cursor moved since the last sample belong to the function on top of the stack in
  between. That function is recorded together with its five callers (a "chain"), so the one face
  writer in `mesh.c` is told apart by who asked: a creature, an effect, or the hands. An owner map
  of the two buffers keeps the last allocation of each word, so a menu loop that draws the same
  primitives for several frames still finds who made them.
- A primitive outside the packet buffers (a global, the main-RAM arena) is attributed to the
  function that linked it: in this build LIBGPU.H's `addPrim` reports each link.
- When the reference renderer walks an ordering table (`gpu_draw_otag`), each primitive is looked up
  in the owner map, then in the links. What neither knows is recorded by its address.
  `DrawPrim` primitives are recorded by their calling chain.
- LIBGPU's `LoadImage`, `StoreImage`, `MoveImage` and `ClearImage` calls are recorded by their
  calling function, with the pixels each one moved.

Code that is not instrumented counts for its instrumented caller. That covers LIBGTE's `RCpoly*`,
the FDAT overlays and the front-end programs (which have no caller in ST.EXE, so they count by
address). The census does not change what the game does: the state comparison still matches on
every schedule with it on.

## Running it

```sh
cmake --preset windows-clang-compare && cmake --build out/windows-clang-compare
cd tools/state-compare
ST_DRAW_CENSUS=$PWD/../../out/census/s_main.txt ./run_case.sh s_main 100000 --port-only
python ../draw-census/census.py ../../out/windows-clang-compare/zeptar.exe ../../out/census/*.txt --md census.md
```

`--port-only` reuses a PCSX-Redux run that is already in `runs/r_<schedule>`. A census needs no
fresh reference run: the reference run only supplies the input sync and the timing. `census.py`
names the addresses with `llvm-nm` (the program has no ASLR). It classifies each site:

- by its context, meaning the first known drawer met walking out from the allocating function
  (`world_draw`, `world_draw_creatures`, ..., `player_draw_equipment_model`);
- otherwise by the decomp source file that defines the function.

It prints three tables: totals per schedule and class, every draw site, and the VRAM transfers.

## Output format

One line each:

- `walks N`: the number of `DrawOTag` calls.
- `prim HOW CHAIN ADDR OP COUNT MAX`:
  - `HOW` is `P` (packet buffer), `L` (linked with `addPrim`), `S` (other memory, through the OT)
    or `D` (`DrawPrim`);
  - `CHAIN` is the function addresses, innermost first, or `0`;
  - `OP` is the first GP0 command byte;
  - `MAX` is the most in one OT walk.
- `vram KIND CHAIN CALLS PIXELS`: `KIND` is the `CENSUS_*` index in `port/include/port/draw_census.h`.
