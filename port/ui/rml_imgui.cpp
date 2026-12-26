// RmlUi's drawing through Dear ImGui (port/ui/rml_imgui.h)
#include "rml_imgui.h"

#include <RmlUi/Core/Log.h>

#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#include "imgui.h"
#include "imgui_internal.h" // (RegisterUserTexture)

#include "button_art.h"
#include "game_art.h"
#include "game_font.h"

extern "C" unsigned char *save_thumb_read(const char *path, int *w, int *h); // (port/platform/save_file.h)

namespace player_menu {

namespace {

constexpr std::string_view art_prefix = "game-art:";

// RmlUi's premultiplied colour as ImGui's straight one
ImU32 straight(Rml::ColourbPremultiplied c) {
    if (c.alpha == 0) {
        return 0;
    }
    auto un = [&](Rml::byte v) { return ImU32(v * 255 / c.alpha > 255 ? 255 : v * 255 / c.alpha); };
    return IM_COL32(un(c.red), un(c.green), un(c.blue), c.alpha);
}

// The game's art is drawn larger than its own pixels, and ImGui's backends sample smoothly: each of its texels goes
// up as this many texels a side, so its pixels stay crisp (the size RmlUi is told stays the game's)
constexpr int art_upscale = 4;

ArtImage upscaled(const ArtImage &image, int by) {
    ArtImage out;
    out.width = image.width * by;
    out.height = image.height * by;
    out.rgba.resize(size_t(out.width) * size_t(out.height) * 4);
    for (int y = 0; y < out.height; y++) {
        for (int x = 0; x < out.width; x++) {
            std::memcpy(&out.rgba[(size_t(y) * size_t(out.width) + size_t(x)) * 4],
                        &image.rgba[(size_t(y / by) * size_t(image.width) + size_t(x / by)) * 4], 4);
        }
    }
    return out;
}

// The image a source names (the game's art, the font) as it is drawn, and the size RmlUi is told; none
struct Loaded {
    ArtImage image;
    int width, height;
};

// a save's thumbnail (port/platform/save_file.h, .stthumb): "save-thumb:<its time>|<its file>"
constexpr std::string_view thumb_prefix = "save-thumb:";

std::optional<Loaded> thumbnail(std::string_view source) {
    std::string_view rest = source.substr(thumb_prefix.size());
    size_t bar = rest.find('|');
    if (bar == std::string_view::npos) {
        return std::nullopt;
    }
    std::string path(rest.substr(bar + 1));
    int w = 0, h = 0;
    unsigned char *pixels = save_thumb_read(path.c_str(), &w, &h);
    if (pixels == nullptr) {
        return std::nullopt;
    }
    ArtImage image;
    image.width = w;
    image.height = h;
    image.rgba.assign(pixels, pixels + size_t(w) * size_t(h) * 4);
    std::free(pixels);
    return Loaded{std::move(image), w, h};
}

std::optional<Loaded> image_of(std::string_view source) {
    if (source.substr(0, thumb_prefix.size()) == thumb_prefix) {
        return thumbnail(source);
    }
    if (source.substr(0, art_prefix.size()) == art_prefix) {
        std::string_view name = source.substr(art_prefix.size());
        std::optional<ArtImage> art = button_art(name);
        if (!art) {
            art = game_art(name);
        }
        if (!art) {
            return std::nullopt;
        }
        return Loaded{upscaled(*art, art_upscale), art->width, art->height};
    }
    if (is_font_atlas_source(source)) {
        std::optional<ArtImage> atlas = font_atlas(source);
        if (!atlas) {
            return std::nullopt;
        }
        int w = atlas->width, h = atlas->height;
        return Loaded{std::move(*atlas), w, h};
    }
    return std::nullopt;
}

// Each kind of drawing the renderer leaves out, logged once
void left_out(bool &logged, const char *what) {
    if (!logged) {
        logged = true;
        Rml::Log::Message(Rml::Log::LT_WARNING, "the player menu does not draw %s", what);
    }
}

} // namespace

struct ImGuiRenderer::Geometry {
    std::vector<ImDrawVert> vertices;
    std::vector<ImDrawIdx> indices;
    bool fits = true; // (more vertices than ImGui's 16-bit indices reach: not drawn)
};

struct ImGuiRenderer::Texture {
    ImTextureData data;
};

ImGuiRenderer::ImGuiRenderer() = default;

ImGuiRenderer::~ImGuiRenderer() {
    // (ImGui's context is gone by now, or the textures were taken back by context_lost: nothing is registered)
}

void ImGuiRenderer::begin_frame(ImDrawList *list) {
    list_ = list;
    free_destroyed();
}

void ImGuiRenderer::end_frame() {
    list_ = nullptr;
}

void ImGuiRenderer::free_destroyed() {
    for (size_t i = 0; i < dying_.size();) {
        ImTextureData &data = dying_[i]->data;
        if (data.Status == ImTextureStatus_Destroyed || !context_live_) {
            if (context_live_ && data.RefCount > 0) {
                ImGui::UnregisterUserTexture(&data);
            }
            dying_.erase(dying_.begin() + long(i));
        } else {
            i++;
        }
    }
}

void ImGuiRenderer::context_lost() {
    if (!context_live_) {
        return;
    }
    for (auto &[handle, texture] : textures_) {
        if (texture->data.RefCount > 0) {
            ImGui::UnregisterUserTexture(&texture->data);
        }
        // (the backend's shutdown destroyed it: made again in the next context)
        texture->data.TexID = ImTextureID_Invalid;
        texture->data.BackendUserData = nullptr;
        texture->data.Status = ImTextureStatus_WantCreate;
    }
    for (auto &texture : dying_) {
        if (texture->data.RefCount > 0) {
            ImGui::UnregisterUserTexture(&texture->data);
        }
    }
    dying_.clear();
    context_live_ = false;
}

void ImGuiRenderer::context_ready() {
    if (context_live_) {
        return;
    }
    context_live_ = true;
    for (auto &[handle, texture] : textures_) {
        ImGui::RegisterUserTexture(&texture->data);
    }
}

Rml::CompiledGeometryHandle ImGuiRenderer::CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
                                                         Rml::Span<const int> indices) {
    auto geometry = std::make_unique<Geometry>();
    geometry->fits = vertices.size() < (1u << 16) || sizeof(ImDrawIdx) > 2;
    geometry->vertices.reserve(vertices.size());
    for (const Rml::Vertex &v : vertices) {
        geometry->vertices.push_back({ImVec2(v.position.x, v.position.y), ImVec2(v.tex_coord.x, v.tex_coord.y),
                                      straight(v.colour)});
    }
    geometry->indices.reserve(indices.size());
    for (int i : indices) {
        geometry->indices.push_back(ImDrawIdx(i));
    }
    uintptr_t handle = next_geometry_++;
    geometries_[handle] = std::move(geometry);
    return Rml::CompiledGeometryHandle(handle);
}

void ImGuiRenderer::RenderGeometry(Rml::CompiledGeometryHandle handle, Rml::Vector2f translation,
                                   Rml::TextureHandle texture) {
    auto found = geometries_.find(uintptr_t(handle));
    if (list_ == nullptr || found == geometries_.end() || !found->second->fits || found->second->indices.empty()) {
        return;
    }
    const Geometry &g = *found->second;
    Texture *tex = nullptr;
    if (texture != 0) {
        auto t = textures_.find(uintptr_t(texture));
        if (t == textures_.end() || !context_live_) {
            return;
        }
        tex = t->second.get();
    }
    if (clipping_) {
        list_->PushClipRect(ImVec2(float(clip_.Left()), float(clip_.Top())),
                            ImVec2(float(clip_.Right()), float(clip_.Bottom())), true);
    }
    if (tex != nullptr) {
        list_->PushTexture(tex->data.GetTexRef());
    }
    // untextured: the font atlas's white texel (ImGui's own way of drawing plain colour)
    ImVec2 white = ImGui::GetDrawListSharedData()->TexUvWhitePixel;
    list_->PrimReserve(int(g.indices.size()), int(g.vertices.size()));
    ImDrawIdx base = ImDrawIdx(list_->_VtxCurrentIdx);
    for (const ImDrawVert &v : g.vertices) {
        list_->_VtxWritePtr->pos = ImVec2(v.pos.x + translation.x, v.pos.y + translation.y);
        list_->_VtxWritePtr->uv = tex != nullptr ? v.uv : white;
        list_->_VtxWritePtr->col = v.col;
        list_->_VtxWritePtr++;
    }
    for (ImDrawIdx i : g.indices) {
        *list_->_IdxWritePtr++ = ImDrawIdx(base + i);
    }
    list_->_VtxCurrentIdx += unsigned(g.vertices.size());
    if (tex != nullptr) {
        list_->PopTexture();
    }
    if (clipping_) {
        list_->PopClipRect();
    }
}

void ImGuiRenderer::ReleaseGeometry(Rml::CompiledGeometryHandle geometry) {
    geometries_.erase(uintptr_t(geometry));
}

Rml::TextureHandle ImGuiRenderer::add_texture(int width, int height, std::vector<unsigned char> rgba) {
    auto texture = std::make_unique<Texture>();
    texture->data.Create(ImTextureFormat_RGBA32, width, height);
    std::memcpy(texture->data.Pixels, rgba.data(), size_t(width) * size_t(height) * 4);
    texture->data.UseColors = true;
    if (context_live_) {
        ImGui::RegisterUserTexture(&texture->data);
    }
    uintptr_t handle = next_texture_++;
    textures_[handle] = std::move(texture);
    return Rml::TextureHandle(handle);
}

Rml::TextureHandle ImGuiRenderer::LoadTexture(Rml::Vector2i &dimensions, const Rml::String &source) {
    std::optional<Loaded> loaded = image_of(source);
    if (!loaded || loaded->image.width <= 0 || loaded->image.height <= 0) {
        Rml::Log::Message(Rml::Log::LT_WARNING, "the player menu has no image %s", source.c_str());
        return 0;
    }
    dimensions = Rml::Vector2i(loaded->width, loaded->height);
    return add_texture(loaded->image.width, loaded->image.height, std::move(loaded->image.rgba));
}

Rml::TextureHandle ImGuiRenderer::GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i dimensions) {
    size_t bytes = size_t(dimensions.x) * size_t(dimensions.y) * 4;
    if (dimensions.x <= 0 || dimensions.y <= 0 || source.size() < bytes) {
        return 0;
    }
    std::vector<unsigned char> rgba(source.begin(), source.begin() + long(bytes));
    for (size_t i = 0; i < bytes; i += 4) { // (premultiplied to straight)
        unsigned a = rgba[i + 3];
        for (size_t c = 0; c < 3 && a != 0; c++) {
            rgba[i + c] = (unsigned char)(rgba[i + c] * 255u / a > 255u ? 255u : rgba[i + c] * 255u / a);
        }
    }
    return add_texture(dimensions.x, dimensions.y, std::move(rgba));
}

void ImGuiRenderer::ReleaseTexture(Rml::TextureHandle handle) {
    auto found = textures_.find(uintptr_t(handle));
    if (found == textures_.end()) {
        return;
    }
    std::unique_ptr<Texture> texture = std::move(found->second);
    textures_.erase(found);
    // the backend destroys it after its last use; until then it lives in dying_
    texture->data.WantDestroyNextFrame = true;
    dying_.push_back(std::move(texture));
}

void ImGuiRenderer::EnableScissorRegion(bool enable) {
    clipping_ = enable;
}

void ImGuiRenderer::SetScissorRegion(Rml::Rectanglei region) {
    clip_ = region;
}

void ImGuiRenderer::SetTransform(const Rml::Matrix4f *transform) {
    static bool logged;
    if (transform != nullptr) {
        left_out(logged, "transforms");
    }
}

void ImGuiRenderer::EnableClipMask(bool enable) {
    static bool logged;
    if (enable) {
        left_out(logged, "clip masks");
    }
}

} // namespace player_menu
