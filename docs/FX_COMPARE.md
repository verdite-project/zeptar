# Spells and magic: native against the oracle (fx-compare)

`tools/fx-compare/fx_compare.py` makes the game show every effect it has and compares the native
renderer's picture of each with the oracle's. It was written for a report by Fatalis: the
Berserker's flame starts as fire under the floor around the caster's circle, which the oracle
shows and the native renderer did not until the fire rose above the floor. The rules it led to are
in [M2_MODELS.md](M2_MODELS.md), section 4, "Effects".

## 1. Showing an effect: `--fx-test`

A port-side test hook (`port/platform/fx_test.c` parses it, `game/st_fx_test.c` runs it after
each counted frame, `st_overlay.c`); it changes nothing unless given. `--fx-test STEP[,STEP...]`,
each step `VBLANK:OP[:ARGS]`, run at the first frame at or after that vblank:

| Step | What it does |
| --- | --- |
| `V:list` | logs the area, the viewer, and every creature type with its live count and the effects its attack scripts (command 48, `arg.hit.effect`) spawn |
| `V:cast:KIND[:DIST]` | the nearest creature of a type that attacks with effect KIND is put DIST units (default its reach) in front of the viewer, facing him, and runs that attack script. A creature not spawned yet is spawned as `creature_update_spawn` does; it is moved to the viewer's block so the visibility lists draw it; the script starts once its model is loaded and it stands still (at most 300 frames) |
| `V:spawn:KIND[:D[:DY]]` | `effect_spawn_attack` of KIND, D ahead, DY up (no caster) |
| `V:magic:ID[:0]` | the player loads magic ID into slot 0 and casts it (`player_load_magic`, `player_cast_magic`) with MP to spare; `:0` loads only |
| `V:heal` | from then on, HP and MP full every frame (a spell can take more than a new character's HP) |
| `V:still` | from then on, every other creature stays where it was |
| `V:trace:N` | for N frames, logs the caster and every live effect slot (kind, mode, model, life, position) |

For example `--teleport 18 --fx-test 300:heal,300:still,700:cast:89:5000` has the BERZERKER of
area 18 cast its flame (effect 89) 5,000 units in front of the player at vblank 700.

## 2. Comparing: effect masks

Native never matches the oracle pixel for pixel (resolution, filtering, light), so the harness
compares where each renderer draws the effect, not the colours. Each case is run twice from the same
start with the same steps (drawing changes no game state, so both runs are the same game frame for
frame):

- all paths drawn, and
- every path but `effect` (`--draw-only world,model,2d,frontend,other`; the oracle's side needs the
  comparison build, `ST_STATE_COMPARE`, whose census classifies the oracle's primitives by path).

Both runs write the oracle's picture and native's for every picture from vblank 700 on
(`--render-compare DIR --render-compare-look modern --render-compare-scale 2 --render-compare-all 1
--render-compare-from 700`: native in the modern look, drawn at 2x and box-filtered to the oracle's
320x240; [M2_CORE.md](M2_CORE.md) section 7). In each renderer the effect's mask is the pixels
whose colour moved by more than 24 in a channel between the two runs. Then, per picture:

- **missing**: oracle effect pixels with no native effect pixel within 2 pixels (what native does
  not show);
- **extra**: the other way round.

A case's missing share is its missing pixels over the oracle's effect pixels, its extra share its
extra pixels over native's. `report.txt` ranks the cases by the missing share; `evidence/<case>.png`
holds the two worst frames for each (oracle | native | the masks over the oracle's picture: red
oracle only, green native only, yellow both); `sheet.png` puts every case's worst frame together.

The cases: the 18 player magics (0..17, cast in area 18) and the 116 creature effects (kinds 48 and
up): for each, the first area (0..41) with a live creature whose attack script spawns it, found by
`list` in every area. 420 vblanks a case, two runs; all 134 take some tens of minutes with 6 jobs.

```sh
python tools/fx-compare/fx_compare.py --exe out/windows-clang-compare/shadowtower.exe \
    --disc "Shadow Tower (USA).cue" --out out/fx-compare [--kinds 89,4] [--jobs 6] [--keep]
```

`--render-compare-effects 1` counts native's effect pixels alone, in any build (native drawn
without and with the effect path): the `fx_berserker_flame` ctest uses it.

## 3. What it found (2026-12-09)

Before (main 10905bc) and after the rules of [M2_MODELS.md](M2_MODELS.md) "Effects"; missing and
extra shares:

| Case | Before | After | What it was |
| --- | --- | --- | --- |
| BERZERKER flame (89) | 0.977 / 0.000 | 0.000 / 0.036 | the reported bug: the flame under the floor hidden by the depth buffer (effect-bias, effect-floor) |
| DEMON WARRIOR (143) | 0.999 / 0.640 | 0.060 / 0.242 | its spell sinks into the floor (effect-bias) |
| HALLOW MAGE cloud (64) | 0.708 / 0.050 | 0.011 / 0.210 | the eye inside the cloud: back faces culled (effect-inside) |
| GARGARAL (140), JINN LORD (85, 86), ARMORED JINN (87), FIRE JINN (88), HOBBLE WORM (77), SAND LEECH (69), GORDORAL (238), STAR SERPENT (58), NECRON (162) | 0.20 to 0.49 missing | 0.00 to 0.10 | parts of spells in floors and walls (effect-bias) |
| ICE SABRE (magic 4), UNHOLY SPIRITS (magic 16) | 0.145, 0.206 | 0.009, 0.000 | effects fogged in the area's colour, glows faded (effect-glow) |
| area 13's ambient haze (all of WORSHIP DOMAIN's casters: FESTER, GORTHAUR, WILDOWESS, WARPOOR, CROSS BREED), and in areas 3, 5, 10, 12, 24, 25, 32, 37 | extra 0.8 to 1.0 | extra 0.00 to 0.18 | large additive billboards at the lens washed the view out (effect-near, effect-size) |

Left as they are, with the reason:

- BARREL SNAIL (57), MYCONID (60), GAZE HOPPER (111): about 10 oracle pixels in all, a sliver at a
  screen edge; noise.
- DEMON'S EYE (222), 0.222 missing of 4,653 pixels: a projectile sliver at the bottom edge, drawn a
  picture earlier in one renderer than in the other (the frames alternate red and green).
- FREAK (71), 0.115: its smoke puff stops about 20 pixels short at a wall's edge that retail's OT
  draws it over; DISGUISE (150), 0.075, and the NECRONs (162-164), up to 0.063: small parts of
  clouds near walls. A follow-up if they are noticed in play.
- WARPOOR (147), 0.114, FANGED WORM (51), 0.050: the edges of the ambient haze (retail's square
  blocks against native's filtered ones) and the haze billboards right at the size limit.
- Extras of 0.05 to 0.24 (DEMON WARRIOR, HALLOW MAGE, ICE SABRE, NECRON 163, RING DEMON, FANGED
  WORM, KING HOPPER, ...): native's soft edges and glows are wider than the oracle's 24-level
  threshold, projectile faces near the eye that the PS1's near cut drops a picture earlier, and
  retail's jagged cuts where a cloud meets near floor pieces. Native shows the effect there and
  retail a PS1 artefact; not copied.
- 35 cases show nothing in either renderer (the 28 creature effects 52, 59, 65, 67, 75, 76, 78,
  80, 84, 95, 115, 116, 127, 128, 131-133, 144, 152-154, 166, 200, 225, 228, 240, 243, 245 and the
  magics 2, 5, 7, 8, 11, 14, 17): not looked into one by one; likely causes are an effect with no
  model to draw, a caster that could not be brought into view (a wall between, a creature fixed
  in place) or a magic that needs a target. They are covered only in that both renderers agree.

## 4. Tests

`fx_berserker_flame` (ctest, any build with the disc): the flame's native effect pixels in the
pictures of its rise (vblanks 781-830); 3 before the fix, 954 with effect-bias alone, 1,420 now; it
asks for 1,000 in at least three pictures.
