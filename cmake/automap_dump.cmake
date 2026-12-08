# The automap's floor plans (docs/AUTOMAP.md, "Tests"): a run teleports into area 12 and dumps every area's plan from
# the disc (--automap-dump); it fails itself when an area has no plan, the player's area built from memory differs
# from the disc's or the player is not on its floor, or the markers do not check out (each area's census off the disc,
# the player's area's from memory, and every way out with a way back). Each area's floor cells must then be within 5% of
# tools/automap/expected_counts.tsv (the plan builder changed: look at the pictures, then write the new counts).
#
#   cmake -DEXE=shadowtower -DDIR=out/test_automap -DDISC=... -DEXPECTED=tools/automap/expected_counts.tsv
#         -P automap_dump.cmake
foreach(v EXE DIR DISC EXPECTED)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "automap_dump: ${v} is not set")
    endif()
endforeach()
file(REMOVE_RECURSE ${DIR})
file(MAKE_DIRECTORY ${DIR})
execute_process(COMMAND ${EXE} --disc ${DISC} --headless --no-audio --renderer oracle --skip-frontend --teleport 12:1
        --max-vblanks 3000 --automap-dump ${DIR}@900
    RESULT_VARIABLE r OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT r EQUAL 0)
    message(FATAL_ERROR "automap_dump: the run failed (${r}):\n${out}")
endif()
string(FIND "${out}" "live area 12: " at)
if(at LESS 0)
    message(FATAL_ERROR "automap_dump: no plan of the player's area:\n${out}")
endif()
# the markers (M4): each area's census off the disc (every marked object has a marker, every way out names its
# area, every key its item: the run fails itself otherwise), the player's from memory, and the way audit
# (M7) the door and gate audit: area 1's lamps (objects 15-21) and area 4's wrapped bodies in their alcoves (objects
# 0-10), gates of modes 0xfe / 0xfd that only animate, have no marker,
# its doors 7 and 9 (models facing along their way) are drawn across their doorways, and every marker of the area is
# shown once its floors are seen (the run fails itself when a door's is not); area 4's creature 58 (table A's entries
# 56-63 are the leaves of the doors of the event button) is the door of its passage 34, not a creature; area 6's
# hanging lamps and area 28's carts (use radius 0: nothing works them) are props with no marker
foreach(want "live area 12 markers: " "ways between areas: 0 with no way back"
        "area 01: object #15 (type 29, kind 50, mode 0xfe) only animates: scenery, no marker"
        "area 04: object #6 (type 32, kind 50, mode 0xfd) only animates: scenery, no marker"
        "area 04: object #10 (type 32, kind 50, mode 0xfe) only animates: scenery, no marker"
        "area 01: door object #7 (yaw 3072) is turned across its doorway"
        "area 01: door object #9 (yaw 0) is turned across its doorway"
        "area 01 doors: 7, 2 turned across their doorway; 14 markers shown of 14 with the area seen; 7 scenery gates"
        "area 04: door creature #58 opens passage #34 (To HUMAN WORLD - HIDDEN REGION), its way out on the door"
        "4 doors of table A, 4 with their passage"
        "area 06: object #31 (type 114, kind 50, mode 0x00, key 272, radius 512) is a prop nothing works"
        "area 28: object #99 (type 200, kind 50, mode 0x00, key 272, radius 1500) is a prop nothing works"
        "area 28: 4 props nothing works (doors or gates of use radius 0)"
        "area 08: gate object #21 (type 17, kind 51, mode 0xfc, key 278, radius 512): on a floor: Locked chest"
        "area 06: gate object #20 (type 126, kind 51, mode 0xfc, lock 255, radius 1024): on a floor: Chest"
        "area 06: 256 floor cells deadly (the area's script kills the player there)"
        "area 28: gate object #47 (type 197, kind 50, mode 0xfc, lock 255, radius 0): on a floor: Mechanism"
        "area 06: gate object #7 (type 117, kind 50, mode 0xfc, lock 240, radius 0): on a floor: Locked mechanism"
        "area 03: gate object #4 (type 85, kind 52, mode 0x00, lock 255, radius 256): on a floor: Switch"
        "area 21: gate object #2 (type 149, kind 52, mode 0xfc, key 276, radius 1200): on a floor: Locked switch"
        "area 12 items: 10 on the ground, 0 more with the items cheat"
        "area 27 items: 8 on the ground, 3 more with the items cheat"
        "area 28 items: 3 on the ground, 5 more with the items cheat"
        # the secret lids (docs/AUTOMAP.md "Secret lids"): area 4's two graves, and no other door on the disc
        "area 04: door object #12 (type 28, mode 0xfc) lies flat (its model 1236 high, 2560 across): a secret lid"
        "area 04: door object #19 (type 28, mode 0xfc) lies flat (its model 1236 high, 2560 across): a secret lid"
        "area 04 items: 8 on the ground, 1 more with the items cheat")
    string(FIND "${out}" "${want}" at)
    if(at LESS 0)
        message(FATAL_ERROR "automap_dump: no \"${want}\" in the log:\n${out}")
    endif()
endforeach()
# the hidden items (docs/AUTOMAP.md "Hidden items"): without the items cheat no item in a shut chest, none a person
# hands over in a scene (area 27's two in the crystal coffin), none an overlay holds (the names are the game's: matched
# as any)
foreach(want "area 27: item #10 [(][^)]*[)] is not shown without the items cheat: Handed over in a scene"
        "area 27: item #11 [(][^)]*[)] is not shown without the items cheat: Handed over in a scene"
        "area 08: item #12 [(][^)]*[)] is not shown without the items cheat: Inside a chest"
        "area 28: item #2 [(][^)]*[)] is not shown without the items cheat: Inside something the area's script opens"
        "area 21: item #28 [(][^)]*[)] is not shown without the items cheat: Held by the area's script"
        "area 04: item #4 [(][^)]*[)] is not shown without the items cheat: Under a lid, until it is opened")
    string(REGEX MATCH "${want}" hit "${out}")
    if(NOT hit)
        message(FATAL_ERROR "automap_dump: no \"${want}\" in the log:\n${out}")
    endif()
endforeach()
file(STRINGS ${EXPECTED} lines REGEX "^[0-9]")
list(LENGTH lines n)
if(NOT n EQUAL 36)
    message(FATAL_ERROR "automap_dump: ${EXPECTED} lists ${n} areas, not 36")
endif()
foreach(line IN LISTS lines)
    string(REPLACE "\t" ";" f "${line}")
    list(GET f 0 area)
    list(GET f 2 want)
    if(area LESS 10)
        set(name "0${area}")
    else()
        set(name "${area}")
    endif()
    set(txt ${DIR}/area_${name}.txt)
    if(NOT EXISTS ${txt} OR NOT EXISTS ${DIR}/area_${name}.png)
        message(FATAL_ERROR "automap_dump: area ${area} was not dumped")
    endif()
    file(STRINGS ${txt} got REGEX "^floor_cells ")
    string(REGEX REPLACE "^floor_cells " "" got "${got}")
    math(EXPR diff "${got} - ${want}")
    if(diff LESS 0)
        math(EXPR diff "0 - ${diff}")
    endif()
    math(EXPR limit "${want} / 20")
    if(diff GREATER limit OR got EQUAL 0)
        message(FATAL_ERROR "automap_dump: area ${area} has ${got} floor cells, ${EXPECTED} says ${want}")
    endif()
endforeach()
message("automap_dump: 36 areas, each within 5% of ${EXPECTED}")
