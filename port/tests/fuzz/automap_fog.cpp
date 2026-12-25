// The automap's file beside a save, .stamap (port/automap/automap_fog.c): read, used on a plan as the game does, and
// written again. What is written must read back.
#include "fuzz_target.h"

#include <cstdlib>
#include <cstring>
#include <vector>

#include <port/automap.h>
#include "../../automap/automap_fog.h"

namespace {

const char *key_of(int area) {
    return area >= 48 && area < 52 ? "mod/area" : "";
}

int number_of(const char *key) {
    return key[0] == 'm' ? 48 : -1;
}

} // namespace

int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    static const AmapAreaNames names = {key_of, number_of};
    AmapFog fog{};
    if (amap_fog_deserialize(&fog, &names, data, size) != 0) {
        return 0;
    }
    // (512 records of a map block, all at the origin: every point of the trail finds its block)
    static const std::vector<unsigned char> records(512 * 64);
    std::vector<AmapTrailCell> cells(AMAP_TRAIL_MAX);
    static PortAutomapPlan plan;
    for (int area = 0; area < AMAP_FOG_AREAS; area++) {
        amap_fog_count(&fog, area, 1);
        amap_fog_trail_count(&fog, area);
        if (fog.area[area] != nullptr) {
            plan.area = area;
            amap_fog_walked_near(&fog, area, records.data(), nullptr, 0, 0, 0, 5000);
            amap_fog_walked_across(&fog, area, records.data(), 0, 0, 0, 1, 5000, 10);
            amap_fog_apply(&fog, &plan, records.data());
            amap_fog_trail_cells(&fog, &plan, records.data(), AMAP_TRAIL_STEPS_MAX, cells.data(), AMAP_TRAIL_MAX);
        }
    }
    unsigned char *written = nullptr;
    const std::size_t length = amap_fog_serialize(&fog, &names, &written);
    AmapFog again{};
    if (length == 0 || amap_fog_deserialize(&again, &names, written, length) != 0) {
        std::puts("a fog written does not read back");
        std::abort();
    }
    std::free(written);
    amap_fog_clear(&again);
    amap_fog_clear(&fog);
    return 0;
}
