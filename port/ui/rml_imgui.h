// RmlUi's drawing through Dear ImGui (port/ui/player_menu.h): RmlUi's triangles go into an ImGui draw list, and its
// textures are ImGui textures the window's ImGui backend makes (OpenGL or Vulkan, port/ui/menu_gpu.h), so the
// player menu draws wherever the F1 menu's ImGui does, with no drawing code of its own.
//
// RmlUi gives premultiplied colours; ImGui blends straight alpha, so colours and texels are turned back to straight
// on the way (the same picture to within rounding). Only what the menu's style sheet uses is drawn: triangles,
// textures and the scissor. Transforms, clip masks, layers, filters and shaders are not (RmlUi then draws the element
// without them; the first use of each is logged once).
//
// Images RmlUi loads by name come from the game's art (game_art.h: "game-art:window") and the font (game_font.h:
// "game-font:2"); any other name loads nothing. Main thread (the menu's), inside an ImGui frame.
#ifndef PORT_UI_RML_IMGUI_H
#define PORT_UI_RML_IMGUI_H

#include <RmlUi/Core/RenderInterface.h>

#include <memory>
#include <unordered_map>
#include <vector>

struct ImDrawList;
struct ImDrawVert;
struct ImTextureData;

namespace player_menu {

class ImGuiRenderer final : public Rml::RenderInterface {
public:
    ImGuiRenderer();
    ~ImGuiRenderer() override;
    ImGuiRenderer(const ImGuiRenderer &) = delete;
    ImGuiRenderer &operator=(const ImGuiRenderer &) = delete;

    // Between ImGui::NewFrame and ImGui::Render: RmlUi's drawing goes into `list` until end_frame. Textures RmlUi let
    // go of are freed once ImGui's backend has.
    void begin_frame(ImDrawList *list);
    void end_frame();
    // The ImGui context is about to go (the graphics API switches, the menu stops): its backend has destroyed the
    // textures; they are taken back from it, their pixels kept
    void context_lost();
    // A new ImGui context: the textures given to it, to be made again by its backend
    void context_ready();

    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
                                                Rml::Span<const int> indices) override;
    void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
                        Rml::TextureHandle texture) override;
    void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override;
    Rml::TextureHandle LoadTexture(Rml::Vector2i &dimensions, const Rml::String &source) override;
    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i dimensions) override;
    void ReleaseTexture(Rml::TextureHandle texture) override;
    void EnableScissorRegion(bool enable) override;
    void SetScissorRegion(Rml::Rectanglei region) override;
    void SetTransform(const Rml::Matrix4f *transform) override;
    void EnableClipMask(bool enable) override;

private:
    struct Geometry;
    struct Texture;
    // a texture of straight RGBA pixels (rows top first) for ImGui's backend to make; its handle
    Rml::TextureHandle add_texture(int width, int height, std::vector<unsigned char> rgba);
    void free_destroyed();

    ImDrawList *list_ = nullptr;
    bool context_live_ = true; // (false between context_lost and context_ready: nothing is registered)
    std::unordered_map<uintptr_t, std::unique_ptr<Geometry>> geometries_;
    uintptr_t next_geometry_ = 1;
    std::unordered_map<uintptr_t, std::unique_ptr<Texture>> textures_;
    uintptr_t next_texture_ = 1;
    std::vector<std::unique_ptr<Texture>> dying_; // let go of: freed once the backend has destroyed them
    bool clipping_ = false;
    Rml::Rectanglei clip_;
};

} // namespace player_menu

#endif
