// The developers' menu's Guide tab (port/ui/guide.h's topics) and the Guide's names off the disc: port/ui/guide_tab.h
#include "guide_tab.h"

#include <cstddef>
#include <string>

#include "imgui.h"

#include "guide.h"
#include "stats_names.h"

extern "C" {
#include <port/controls.h>
}

// ---- the developers' menu's Guide tab ------------------------------------------------------------------------------
// The Guide's words are port/ui/guide.cpp's (the player menu's Guide shows the same); its names are the disc's
void stats_guide_use_disc_names() {
    guide_set_names(GuideNames{[](int i) { return attribute_short(i % 14); }, [](int i) { return element_name(i % 6); },
                               [](int i) { return damage_kind_name(i % 3); }});
}

void stats_guide_tab() {
    stats_guide_use_disc_names();
    auto binding = [](int action) { return port_controls_binding(action, 0); };
    for (int t = 0; t < guide_topic_count(); t++) {
        if (!ImGui::CollapsingHeader(guide_topic_title(t), t == 0 ? ImGuiTreeNodeFlags_DefaultOpen : 0)) {
            continue;
        }
        ImGui::PushID(t);
        ImGui::Indent();
        int table = 0;
        for (const GuideBlock &b : guide_blocks(t)) {
            switch (b.kind) {
            case GuideBlockKind::summary:
                ImGui::TextWrapped("%s", guide_plain(b.text, binding).c_str());
                break;
            case GuideBlockKind::heading:
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(0.95f, 0.6f, 0.25f, 1.0f), "%s", guide_plain(b.text, binding).c_str());
                break;
            case GuideBlockKind::text:
                ImGui::TextWrapped("%s", guide_plain(b.text, binding).c_str());
                break;
            case GuideBlockKind::bullet:
                ImGui::Bullet();
                ImGui::TextWrapped("%s", guide_plain(b.text, binding).c_str());
                break;
            case GuideBlockKind::table: {
                int columns = b.rows.empty() ? 1 : int(b.rows[0].size());
                ImGui::PushID(table++);
                if (ImGui::BeginTable("t", columns, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingStretchProp)) {
                    for (size_t r = 0; r < b.rows.size(); r++) {
                        ImGui::TableNextRow();
                        for (int c = 0; c < columns && size_t(c) < b.rows[r].size(); c++) {
                            ImGui::TableSetColumnIndex(c);
                            std::string cell = guide_plain(b.rows[r][size_t(c)], binding);
                            if (b.header && r == 0) {
                                ImGui::TextDisabled("%s", cell.c_str());
                            } else {
                                ImGui::TextWrapped("%s", cell.c_str());
                            }
                        }
                    }
                    ImGui::EndTable();
                }
                ImGui::PopID();
                break;
            }
            }
        }
        ImGui::Unindent();
        ImGui::PopID();
    }
}
