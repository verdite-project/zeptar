// The F1 menu's Controls tab (port/ui/menu_rows.h, docs/F1_MENU.md): the keyboard and mouse controls
// (port/include/port/controls.h, docs/CONTROLS.md). The mouse settings, then every action's bindings: click a
// binding, then press the key, mouse button or controller button for it (Escape or F1 cancels, Delete empties, 5 s). Changes save to [controls] at once.
// A key or button bound to more than one action is highlighted (both act at each press).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "imgui.h"

#include <port/control_schemes.h>
#include <port/controls.h>

#include "menu_rows.h"

namespace menu {

namespace {

const ImVec4 colour_dim(0.62f, 0.62f, 0.62f, 1.0f);
const ImVec4 colour_clash(0.62f, 0.22f, 0.14f, 1.0f);
const ImVec4 colour_clash_hover(0.75f, 0.30f, 0.20f, 1.0f);
const ImVec4 colour_warn(0.95f, 0.55f, 0.35f, 1.0f);

int listen_action = -1, listen_slot = -1;
int clashes;

void save() {
    port_controls_save();
}

void mouse_settings() {
    ImGui::SeparatorText("Mouse");
    float sens = (float)port_controls_mouse_sensitivity();
    ImGui::SetNextItemWidth(320.0f);
    if (ImGui::SliderFloat("Sensitivity", &sens, 0.05f, 5.0f, "%.2f", ImGuiSliderFlags_Logarithmic)) {
        port_controls_set_mouse_sensitivity(sens);
        save();
    }
    bool look = port_controls_mouse_look() != 0;
    if (ImGui::Checkbox("Mouse look", &look)) {
        port_controls_set_mouse_look(look);
        save();
    }
    ImGui::SameLine(0.0f, 30.0f);
    bool invert = port_controls_mouse_invert_y() != 0;
    if (ImGui::Checkbox("Invert Y", &invert)) {
        port_controls_set_mouse_invert_y(invert);
        save();
    }
    ImGui::SameLine(0.0f, 30.0f);
    bool lead = port_controls_mouse_lead() != 0;
    if (ImGui::Checkbox("Mouse lead", &lead)) {
        port_controls_set_mouse_lead(lead);
        save();
    }
    ImGui::TextColored(colour_dim, "Mouse lead turns the view with the mouse immediately instead of once per game update.");
    ImGui::TextColored(colour_dim, "%s releases the mouse; click the window to capture it again.", port_controls_first_key(PORT_ACT_RELEASE_MOUSE));
    bool menus = port_controls_menu_mouse() != 0;
    if (ImGui::Checkbox("Mouse in menus", &menus)) {
        port_controls_set_menu_mouse(menus);
        save();
    }
    ImGui::TextColored(colour_dim, "Mouse in menus enables the pointer: hovering moves the cursor, a click confirms, the wheel");
    ImGui::TextColored(colour_dim, "scrolls and a right-click goes back. When off, clicks only confirm or go back.");
}

// the other actions `name` would also do at the same press (port_actions_clash), comma-separated
std::string also_bound(int action, const char *name) {
    std::string out;
    for (int b = 0; b < port_controls_action_count(); b++) {
        if (!port_actions_clash(action, b) || (port_controls_name_is_pad(name) && port_actions_two_controllers(action, b))) {
            continue;
        }
        for (int s = 0; s < PORT_CONTROLS_MAX_BINDS; s++) {
            if (std::strcmp(port_controls_binding(b, s), name) == 0) {
                out += out.empty() ? "" : ", ";
                out += port_controls_action_label(b);
                break;
            }
        }
    }
    return out;
}

void bindings() {
    ImGui::SeparatorText("Keys and Buttons");
    if (listen_action >= 0 && !port_controls_listening()) {
        save(); /* the press came (or Escape cancelled it) */
        listen_action = listen_slot = -1;
    }
    const int slots = PORT_CONTROLS_MAX_BINDS;
    if (ImGui::BeginTable("binds", 1 + slots, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthStretch, 2.0f);
        ImGui::TableSetupColumn("Key", ImGuiTableColumnFlags_WidthStretch, 1.5f);
        ImGui::TableSetupColumn("Also", ImGuiTableColumnFlags_WidthStretch, 1.5f);
        ImGui::TableSetupColumn("Controller", ImGuiTableColumnFlags_WidthStretch, 1.5f);
        ImGui::TableSetupColumn("Also##pad", ImGuiTableColumnFlags_WidthStretch, 1.5f);
        ImGui::TableHeadersRow();
        clashes = 0;
        for (int a = 0; a < port_controls_action_count(); a++) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text("%s%s", port_action_context(a) != PORT_CONTEXT_VERSUS ? "" : a < PORT_ACT_VERSUS_2P ? "Versus 1P: " : "Versus 2P: ",
                        port_controls_action_label(a));
            for (int s = 0; s < slots; s++) {
                ImGui::TableNextColumn();
                char label[96];
                const char *name = port_controls_binding(a, s);
                if (listen_action == a && listen_slot == s) {
                    std::snprintf(label, sizeof label, "press a key or button...##%d_%d", a, s);
                } else {
                    std::snprintf(label, sizeof label, "%s##%d_%d", name[0] ? name : "-", a, s);
                }
                std::string clash = name[0] ? also_bound(a, name) : std::string();
                if (!clash.empty()) {
                    clashes++;
                    ImGui::PushStyleColor(ImGuiCol_Button, colour_clash);
                    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colour_clash_hover);
                }
                if (ImGui::Button(label, ImVec2(-1.0f, 0.0f)) && listen_action < 0) {
                    listen_action = a;
                    listen_slot = s;
                    port_controls_listen(a, s);
                }
                if (!clash.empty()) {
                    ImGui::PopStyleColor(2);
                    ImGui::SetItemTooltip("Also bound to: %s", clash.c_str());
                }
                if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && listen_action < 0 && name[0]) {
                    port_controls_set_binding(a, s, nullptr);
                    save();
                }
            }
        }
        ImGui::EndTable();
    }
    if (clashes > 0) {
        ImGui::TextColored(colour_warn, "Highlighted keys are bound to more than one action. Each press does both.");
    }
    ImGui::TextColored(colour_dim, "Click a binding, then press the key, mouse button or controller button within 5 s (Escape or F1 cancels, Delete empties it). Right-click clears.");
    ImGui::TextColored(colour_dim, "A key can have one action in play and another in menus.");
    ImGui::TextUnformatted("Defaults:");
    for (int s = 0; s < PORT_SCHEME_COUNT; s++) {
        ImGui::SameLine();
        if (ImGui::Button(port_scheme_title(s))) {
            port_controls_apply_scheme(s); // (its own slots: the keys, or the controller's)
            save();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset everything")) {
        port_controls_reset_defaults();
        save();
    }
    ImGui::TextColored(colour_dim, "Last applied: %s.", port_scheme_title(port_controls_scheme()));
    ImGui::Spacing();
    ImGui::TextColored(colour_dim, "In menus the controller's left stick acts as the D-pad.");
    ImGui::TextColored(colour_dim, "Fast forward runs the game at 5x speed while it is held.");
    ImGui::TextColored(colour_dim, "In menus Enter or a click always confirms, and Escape or a right-click always goes back.");
    ImGui::TextColored(colour_dim, "On two-page screens (the area list, a creature's entry) left and right flip the pages.");
}

} // namespace

void controls_tab() {
    mouse_settings();
    bindings();
}

int controls_apply(const char *key, const char *value) {
    if (std::strcmp(key, "mouse_sensitivity") == 0) {
        port_controls_set_mouse_sensitivity(std::atof(value));
    } else if (std::strcmp(key, "mouse_look") == 0) {
        port_controls_set_mouse_look(std::atoi(value) != 0);
    } else if (std::strcmp(key, "mouse_invert_y") == 0) {
        port_controls_set_mouse_invert_y(std::atoi(value) != 0);
    } else if (std::strcmp(key, "mouse_lead") == 0) {
        port_controls_set_mouse_lead(std::atoi(value) != 0);
    } else if (std::strcmp(key, "menu_mouse") == 0) {
        port_controls_set_menu_mouse(std::atoi(value) != 0);
    } else {
        int a = 0;
        while (a < port_controls_action_count() && std::strcmp(port_controls_action_id(a), key) != 0) {
            a++;
        }
        if (a == port_controls_action_count() || port_controls_set_binding(a, 0, value) != 0) {
            return -1;
        }
    }
    save();
    return 0;
}

} // namespace menu
