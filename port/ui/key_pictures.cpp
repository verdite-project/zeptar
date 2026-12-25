// The keys and the mouse as pictures (key_pictures.h): each a height above the board at each point and a light legend
// on it, lit. A body is lit once for its width and height and kept, bare and as if printed all over; a key's letters or
// the mouse's button then choose between the two at each texel, so a page of keys costs a few bodies. From Verdite1's
// keycap_pictures.cpp, Holyland's key_pictures.cpp before it; the wheel's two directions are Zeptar's.
#include "key_pictures.h"

#include "key_letters.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <map>
#include <utility>
#include <vector>

namespace player_menu {
namespace {
// A letter key's width and height, in the units the shapes below are made in.
constexpr float key_unit = 23.0f;

enum class MouseButton : unsigned char { None, Left, Middle, Right, Back, Forward, WheelUp, WheelDown };

using Vec3 = std::array<double, 3>;

// What a key or the mouse is drawn as, in units from its picture's corner.
class Shape {
public:
    virtual ~Shape() = default;
    // How far outside its outline a point is (negative: inside).
    [[nodiscard]] virtual float outside(float x, float y) const = 0;
    // How high it stands at a point inside it, in units.
    [[nodiscard]] virtual float height(float x, float y) const = 0;
    [[nodiscard]] virtual float tallest() const = 0;
};

struct RoundedBox {
    float x0, y0, x1, y1, radius;

    [[nodiscard]] float distance(float x, float y) const {
        const float dx = x - std::clamp(x, x0 + radius, x1 - radius);
        const float dy = y - std::clamp(y, y0 + radius, y1 - radius);
        return std::sqrt((dx * dx) + (dy * dy)) - radius;
    }
};

// A letter key is a unit square with a gap round it; each unit more adds a unit, as a keyboard spaces them.
constexpr float key_gap = 3.0f;
constexpr float key_height = key_unit - key_gap;
// How much of its sides shows (seen a little from the front) and how tall it stands.
constexpr float key_side = 1.9f, key_back = 0.8f, key_front = 3.6f, key_tall = 2.6f;
constexpr float key_corner = 1.7f, key_top_corner = 1.5f;
constexpr float key_dish = 0.22f; // (how deep its top is scooped, side to side)
constexpr float shadow_dy = 0.7f, shadow_soft = 1.4f, shadow_alpha = 0.6f;
constexpr float key_label_margin = 1.6f, key_label_height = 7.0f;

// The plastic and the light, linear. Lit from above, behind and to the left, as a room is.
struct Material {
    double plastic, legend; // (how much of the light each gives back)
    double ambient;
    double gloss, sheen; // (a sharp highlight's strength and a broad one's)
    double gloss_power, sheen_power;
};
constexpr Material material = {0.012, 0.62, 0.45, 0.22, 0.012, 70.0, 6.0};
constexpr Vec3 light_from = {-0.38, -0.62, 0.69}; // (x right, y down the picture, z toward the eye)
constexpr Vec3 eye_at = {0.0, 0.42, 0.91};
constexpr Vec3 tint = {1.0, 1.0, 1.04}; // (the plastic's: a little cool)

Vec3 normalised(Vec3 v) {
    const double length = std::sqrt((v[0] * v[0]) + (v[1] * v[1]) + (v[2] * v[2]));
    return {v[0] / length, v[1] / length, v[2] / length};
}

double dot(const Vec3 &a, const Vec3 &b) {
    return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]);
}

double srgb(double linear) {
    linear = std::clamp(linear, 0.0, 1.0);
    return linear <= 0.0031308 ? 12.92 * linear : (1.055 * std::pow(linear, 1 / 2.4)) - 0.055;
}

std::uint8_t byte(double share) {
    return static_cast<std::uint8_t>(std::clamp(std::lround(255 * share), 0L, 255L));
}

// A shape's colour at a point inside it, linear: the bare plastic's, and the legend's were it there.
struct Lit {
    Vec3 bare{}, printed{};
};

Lit lit(const Shape &shape, float x, float y) {
    constexpr float e = 0.12f;
    const Vec3 normal = normalised({-(shape.height(x + e, y) - shape.height(x - e, y)) / (2 * e),
                                    -(shape.height(x, y + e) - shape.height(x, y - e)) / (2 * e), 1.0});
    const Vec3 light = normalised(light_from), eye = normalised(eye_at);
    const Vec3 half = normalised({light[0] + eye[0], light[1] + eye[1], light[2] + eye[2]});
    const double facing = std::max(dot(normal, light), 0.0), towards_half = std::max(dot(normal, half), 0.0);
    // (darker where it meets the board)
    const double occlusion =
        0.45 + (0.55 * std::clamp(static_cast<double>(shape.height(x, y)) / (0.6 * shape.tallest()), 0.0, 1.0));
    const double received = ((material.ambient * (0.6 + (0.4 * normal[2]))) + facing) * occlusion;
    const double gloss = material.gloss * std::pow(towards_half, material.gloss_power) * occlusion;
    const double sheen = material.sheen * std::pow(towards_half, material.sheen_power) * occlusion;
    Lit out;
    for (std::size_t i = 0; i < 3; ++i) {
        out.bare[i] = (material.plastic * received * tint[i]) + gloss + sheen;
        out.printed[i] = (material.legend * received * tint[i]) + (gloss * 0.3) + sheen; // (ink shines less)
    }
    return out;
}

// A key: its body where it meets the board and its top face.
class Key final : public Shape {
public:
    explicit Key(float width_u)
        : body_{key_gap / 2, key_gap / 2, (key_gap / 2) + (key_unit * width_u) - key_gap, (key_gap / 2) + key_height,
                key_corner},
          top_{body_.x0 + key_side, body_.y0 + key_back, body_.x1 - key_side, body_.y1 - key_front, key_top_corner} {}

    [[nodiscard]] float outside(float x, float y) const override { return body_.distance(x, y); }
    [[nodiscard]] float height(float x, float y) const override {
        const float outside_top = top_.distance(x, y);
        if (outside_top <= 0) {
            const float across = ((2 * x) - top_.x0 - top_.x1) / (top_.x1 - top_.x0);
            return key_tall - (key_dish * (1 - (across * across)));
        }
        const float inside_body = std::max(-body_.distance(x, y), 0.0f);
        const float s = inside_body / (inside_body + outside_top); // (0 at the board, 1 at the top's edge)
        return key_tall * static_cast<float>(1 - std::pow(1 - s, 2.4));
    }
    [[nodiscard]] float tallest() const override { return key_tall; }

    // Its label, in the middle of its top and no wider than it.
    [[nodiscard]] LetterText label(std::string_view label) const {
        float height = key_label_height;
        const float room = top_.x1 - top_.x0 - (2 * key_label_margin);
        if (const float unit_width = LetterText::width_for(label, 1); unit_width > 0) {
            height = std::min(height, room / unit_width);
        }
        return {label, (top_.x0 + top_.x1) / 2, (top_.y0 + top_.y1) / 2, height};
    }

private:
    RoundedBox body_, top_;
};

// A mouse seen from above, its front up: two buttons split by a groove, the wheel between them, two side buttons on its
// left.
constexpr float mouse_x = key_unit / 2, mouse_y = (key_unit / 2) - 0.3f;
constexpr float mouse_half_width = 5.9f, mouse_half_length = 9.4f;
constexpr float mouse_tall = 2.8f;
constexpr float mouse_squareness = 2.7f; // (its outline's power: 2 an ellipse, higher squarer)
constexpr float mouse_split = mouse_y - (0.2f * mouse_half_length); // (where the buttons end)
constexpr float groove_width = 0.35f, groove_depth = 0.45f;

class Mouse final : public Shape {
public:
    [[nodiscard]] float outside(float x, float y) const override { return (reach(x, y) - 1.0f) * mouse_half_width; }
    [[nodiscard]] float height(float x, float y) const override {
        const float r = std::min(reach(x, y), 1.0f);
        // (a low dome, highest behind its middle where the palm lies)
        const float back = 0.85f + (0.15f * std::clamp(((y - mouse_y) / mouse_half_length) + 0.3f, 0.0f, 1.0f));
        float h = mouse_tall * back * std::pow(1.0f - std::pow(r, 4.0f), 0.45f);
        if (y < mouse_split) {
            h -= groove(x - mouse_x);
        }
        if (std::abs(x - mouse_x) < mouse_half_width) {
            h -= groove(y - mouse_split);
        }
        if (on_wheel(x, y)) {
            h += 0.25f;
        }
        return std::max(h, 0.0f);
    }
    [[nodiscard]] float tallest() const override { return mouse_tall; }

    // Whether a point is on that button, the one drawn in the legend's colour.
    static bool on_button(MouseButton button, float x, float y) {
        const float side = mouse_half_width * width_at(y) * 0.6f;
        const bool front = y < mouse_split - groove_width && !on_wheel(x, y);
        switch (button) {
        case MouseButton::Left: return front && x < mouse_x - groove_width;
        case MouseButton::Right: return front && x > mouse_x + groove_width;
        case MouseButton::Middle: return on_wheel(x, y);
        case MouseButton::WheelUp: return on_wheel(x, y) || on_arrow(x, y, true);
        case MouseButton::WheelDown: return on_wheel(x, y) || on_arrow(x, y, false);
        case MouseButton::Back: return x < mouse_x - side && y > mouse_y + 0.4f && y < mouse_y + 4.0f;
        case MouseButton::Forward: return x < mouse_x - side && y > mouse_y - 3.6f && y < mouse_y;
        case MouseButton::None: return false;
        }
        return false;
    }
private:
    // (a little narrower at its front than its back)
    static float width_at(float y) {
        return 1.0f + (0.1f * std::clamp((y - mouse_y) / mouse_half_length, -1.0f, 1.0f));
    }
    // How far out a point is, its outline 1.
    static float reach(float x, float y) {
        const float dx = std::abs(x - mouse_x) / (mouse_half_width * width_at(y));
        const float dy = std::abs(y - mouse_y) / mouse_half_length;
        return std::pow(std::pow(dx, mouse_squareness) + std::pow(dy, mouse_squareness), 1.0f / mouse_squareness);
    }
    static float groove(float d) { return groove_depth * std::exp(-(d * d) / (groove_width * groove_width)); }
    static bool on_wheel(float x, float y) {
        return std::abs(x - mouse_x) < 1.0f && y > mouse_y - (0.66f * mouse_half_length) &&
               y < mouse_y - (0.3f * mouse_half_length);
    }

    // An arrow on the palm, the way the wheel turns.
    static bool on_arrow(float x, float y, bool up) {
        constexpr float top = mouse_y + 0.6f, tall = 4.2f, half_width = 3.0f;
        const float along = (y - top) / tall;
        return along >= 0 && along <= 1 && std::abs(x - mouse_x) <= half_width * (up ? along : 1 - along);
    }
};

struct Texel {
    Lit colour;       // (the shape's; black where only its shadow is)
    double share = 0; // (how much of the texel the shape and its shadow cover)
};

struct Body {
    int width = 0, height = 0; // pixels
    float step = 0;            // (units a pixel)
    std::vector<Texel> texels;
};

// One texel of a body, (x, y) to (x + size, y + size), sampled `samples` times each way.
Texel texel_at(const Shape &shape, float x, float y, float size, int samples) {
    Texel out;
    double cover = 0, shadow = 0;
    for (int sy = 0; sy < samples; ++sy) {
        for (int sx = 0; sx < samples; ++sx) {
            const float px = x + (size * (static_cast<float>(sx) + 0.5f) / static_cast<float>(samples));
            const float py = y + (size * (static_cast<float>(sy) + 0.5f) / static_cast<float>(samples));
            if (shape.outside(px, py) <= 0) {
                const Lit c = lit(shape, px, py);
                for (std::size_t i = 0; i < 3; ++i) {
                    out.colour.bare[i] += c.bare[i];
                    out.colour.printed[i] += c.printed[i];
                }
                cover += 1;
                continue;
            }
            const float fade = std::clamp(1.0f - (shape.outside(px, py - shadow_dy) / shadow_soft), 0.0f, 1.0f);
            shadow += shadow_alpha * fade * fade;
        }
    }
    out.share = (cover + shadow) / (samples * samples);
    for (std::size_t i = 0; i < 3 && cover + shadow > 0; ++i) {
        out.colour.bare[i] /= cover + shadow;
        out.colour.printed[i] /= cover + shadow;
    }
    return out;
}

// A shape width_u units of a letter key wide, `rows` pixels tall. The larger it is, the fewer samples its edges need.
Body body_of(const Shape &shape, float width_u, int rows) {
    const int samples = rows < 40 ? 4 : rows < 64 ? 3 : 2;
    Body out;
    out.width = std::max(1, static_cast<int>(std::lround(width_u * static_cast<float>(rows))));
    out.height = rows;
    out.step = key_unit / static_cast<float>(rows);
    out.texels.reserve(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height));
    for (int y = 0; y < out.height; ++y) {
        for (int x = 0; x < out.width; ++x) {
            out.texels.push_back(texel_at(shape, static_cast<float>(x) * out.step, static_cast<float>(y) * out.step,
                                          out.step, samples));
        }
    }
    return out;
}

// The bodies of the height asked for last, by their width in dp (the menu shows one height at a time); 0: the mouse.
const Body &kept_body(int width, int rows) {
    static std::map<int, Body> bodies;
    static int bodies_rows;
    if (rows != bodies_rows) {
        bodies.clear();
        bodies_rows = rows;
    }
    auto found = bodies.find(width);
    if (found == bodies.end()) {
        const float width_u = static_cast<float>(width) / 16.0f;
        Body body = width == 0 ? body_of(Mouse(), 1.0f, rows) : body_of(Key(width_u), width_u, rows);
        found = bodies.emplace(width, std::move(body)).first;
    }
    return found->second;
}

// The body with ink(x, y), 0 to 1, of the legend at each point; straight alpha.
template <typename Ink> ArtImage printed(const Body &body, Ink ink) {
    constexpr int samples = 4;
    ArtImage out;
    out.width = body.width;
    out.height = body.height;
    out.rgba.reserve(body.texels.size() * 4);
    for (int y = 0; y < body.height; ++y) {
        for (int x = 0; x < body.width; ++x) {
            const Texel &texel = body.texels[out.rgba.size() / 4];
            float inked = 0;
            for (int i = 0; i < samples * samples && texel.share > 0; ++i) {
                inked += ink((static_cast<float>(x) + ((static_cast<float>(i % samples) + 0.5f) / samples)) * body.step,
                             (static_cast<float>(y) + ((static_cast<float>(i / samples) + 0.5f) / samples)) * body.step);
            }
            const double share = inked / (samples * samples);
            for (std::size_t c = 0; c < 3; ++c) {
                const double bare = texel.colour.bare[c];
                out.rgba.push_back(byte(srgb(bare + ((texel.colour.printed[c] - bare) * share))));
            }
            out.rgba.push_back(byte(texel.share));
        }
    }
    return out;
}

// ---- The pictures' names ------------------------------------------------------------------------------------------
constexpr std::string_view key_prefix = "key:", mouse_prefix = "mouse-key:";
constexpr int least_rows = 8, most_rows = 256;

constexpr struct {
    std::string_view name;
    MouseButton button;
} mouse_buttons[] = {
    {"left", MouseButton::Left},           {"middle", MouseButton::Middle},
    {"right", MouseButton::Right},         {"x1", MouseButton::Back},
    {"x2", MouseButton::Forward},          {"wheelup", MouseButton::WheelUp},
    {"wheeldown", MouseButton::WheelDown},
};

// The cap as it is printed: its arrow, and ~ for TILDE (the map's pixel cap: the game's font has no ~).
KeyCap printed_cap(KeyCap cap) {
    constexpr struct {
        std::string_view picture, label;
    } arrows[] = {{"keycap-arrow:up", "\x18"},
                  {"keycap-arrow:down", "\x19"},
                  {"keycap-arrow:right", "\x1a"},
                  {"keycap-arrow:left", "\x1b"}};
    for (const auto &arrow : arrows) {
        if (cap.picture == arrow.picture) {
            cap.label = arrow.label;
        }
    }
    if (cap.label == "TILDE") {
        cap.label = "~";
        cap.width = 16;
    }
    return cap;
}

// The number at the start of text, its digits and the ':' after them taken off; -1 when there is none.
int take_number(std::string_view &text) {
    int n = 0;
    std::size_t i = 0;
    for (; i < text.size() && text[i] >= '0' && text[i] <= '9' && n < 10000; ++i) {
        n = (n * 10) + (text[i] - '0');
    }
    if (i == 0 || i >= text.size() || text[i] != ':') {
        return -1;
    }
    text.remove_prefix(i + 1);
    return n;
}

int hex_digit(char c) {
    return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

std::optional<std::string> from_hex(std::string_view hex) {
    if (hex.empty() || hex.size() % 2 != 0) {
        return std::nullopt;
    }
    std::string out;
    for (std::size_t i = 0; i < hex.size(); i += 2) {
        const int high = hex_digit(hex[i]), low = hex_digit(hex[i + 1]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        out += static_cast<char>((high * 16) + low);
    }
    return out;
}

float scale_now = 4.0f; // (pixels a dp)

std::string escaped(std::string_view text) {
    std::string out;
    for (const char c : text) {
        out += c == '&' ? "&amp;" : c == '<' ? "&lt;" : c == '>' ? "&gt;" : std::string(1, c);
    }
    return out;
}
} // namespace

std::string key_picture_name(const KeyCap &shown, int rows) {
    const KeyCap cap = printed_cap(shown);
    rows = std::clamp(rows, least_rows, most_rows);
    if (constexpr std::string_view mouse = "mouse:"; cap.picture.starts_with(mouse)) {
        return std::string(mouse_prefix) + std::to_string(rows) + ":" + cap.picture.substr(mouse.size());
    }
    if (!cap.picture.starts_with("keycap")) {
        return "";
    }
    std::string label = cap.label;
    if (label.empty() || !letters_drawable(label)) {
        label = "?"; // (SDL's key names are ASCII, which the letters have whole)
    }
    std::string out = std::string(key_prefix) + std::to_string(rows) + ":" + std::to_string(cap.width) + ":";
    for (const char c : label) {
        char hex[3];
        std::snprintf(hex, sizeof hex, "%02X", static_cast<unsigned>(static_cast<unsigned char>(c)));
        out += hex;
    }
    return out;
}

std::optional<ArtImage> key_picture(std::string_view name) {
    const bool is_mouse = name.starts_with(mouse_prefix);
    if (!is_mouse && !name.starts_with(key_prefix)) {
        return std::nullopt;
    }
    name.remove_prefix((is_mouse ? mouse_prefix : key_prefix).size());
    const int rows = take_number(name);
    if (rows < least_rows || rows > most_rows) {
        return std::nullopt;
    }
    if (is_mouse) {
        for (const auto &[button_name, button] : mouse_buttons) {
            if (name == button_name) {
                return printed(kept_body(0, rows), [b = button](float x, float y) {
                    return Mouse::on_button(b, x, y) ? 1.0f : 0.0f;
                });
            }
        }
        return std::nullopt;
    }
    const int width = take_number(name);
    const std::optional<std::string> label = from_hex(name);
    if (width < 12 || width > 128 || !label || !letters_drawable(*label)) {
        return std::nullopt;
    }
    const LetterText letters = Key(static_cast<float>(width) / 16.0f).label(*label);
    return printed(kept_body(width, rows), [&](float x, float y) { return letters.ink(x, y); });
}

void set_key_scale(float pixels_a_dp) {
    scale_now = pixels_a_dp;
}

std::string key_rml(std::string_view name) {
    KeyCap cap = printed_cap(key_cap(name));
    if (cap.width <= 0) {
        return "";
    }
    const std::string picture = key_picture_name(cap, static_cast<int>(std::lround(16.0f * scale_now)));
    const bool key = cap.picture.starts_with("keycap"); // (its face, not its base, on the line: menu.rcss kc.key)
    if (!picture.empty()) {
        cap.picture = picture;
        cap.label.clear();
        if (!key) {
            cap.width = 16; // (the mouse stands in a square)
        }
    }
    char style[200];
    std::snprintf(style, sizeof style, "width: %ddp; height: %ddp; decorator: image(game-art:%s);", cap.width,
                  cap.height, cap.picture.c_str());
    const bool small = cap.small_label && !cap.label.empty();
    return std::string(key ? "<kc class=\"key\" style=\"" : "<kc style=\"") + style + "\">" + (small ? "<t>" : "") +
           escaped(cap.label) + (small ? "</t>" : "") + "</kc>";
}

} // namespace player_menu
