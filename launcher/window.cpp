// The launcher's window (window.h): SDL3, RmlUi, and RmlUi's triangles drawn with SDL_RenderGeometryRaw
#include "window.h"

#include <SDL3/SDL.h>

#include <RmlUi/Core.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/Elements/ElementFormControl.h>
#include <RmlUi/Core/StringUtilities.h>

#include <port/ui_text.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

#include "fonts.h"
#include "game_art.h"
#include "launcher_files.h"
#include "rml_text.h"
#include "text_fonts.h"
#include "ui_text.h"
#include "window_icon.h"

namespace launcher {
namespace {

constexpr int width_dp = 900, height_dp = 640; // the window's size at a display scale of 1
constexpr Sint32 idle_wait_ms = 100;           // a command's progress and the chooser's answer still show this soon
constexpr int shot_frame = 10;                 // ZEPTAR_LAUNCHER_SHOT: the frame saved, once the page has settled
constexpr const char *art_prefix = "art:";     // launcher.rcss's pictures drawn by the F1 menu's code (game_art.h)

// ZEPTAR_LAUNCHER_SHOT=FILE.bmp (checking the pages without a screenshot of the desktop): the window's picture at
// the tenth frame of a page (with ZEPTAR_LAUNCHER_SHOT_PAGE=NAME.rml, of that page; ZEPTAR_LAUNCHER_SHOT_FRAME=N, the
// Nth), then the launcher ends
bool shooting() {
    const char *file = SDL_getenv("ZEPTAR_LAUNCHER_SHOT");
    return file && *file;
}

void save_shot(SDL_Renderer *renderer, const std::string &page, int frame) {
    const char *file = SDL_getenv("ZEPTAR_LAUNCHER_SHOT");
    const char *wanted = SDL_getenv("ZEPTAR_LAUNCHER_SHOT_PAGE");
    const char *at = SDL_getenv("ZEPTAR_LAUNCHER_SHOT_FRAME"); // (later, for a page that changes: a check's answer)
    const int when = at && std::atoi(at) > 0 ? std::atoi(at) : shot_frame;
    if (!file || !*file || frame != when || (wanted && *wanted && page != wanted))
        return;
    SDL_Surface *picture = SDL_RenderReadPixels(renderer, nullptr);
    if (!picture || !SDL_SaveBMP(picture, file))
        std::fprintf(stderr, "[launcher] ZEPTAR_LAUNCHER_SHOT: %s\n", SDL_GetError());
    else
        std::fprintf(stderr, "[launcher] saved the window's picture to %s\n", file);
    SDL_DestroySurface(picture);
    std::fflush(nullptr);
    std::_Exit(0);
}

float display_scale() {
    return std::clamp(SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay()), 1.0f, 3.0f);
}

// ---- RmlUi's ties: the clock, the log, the pointer, the clipboard, the carried files -------------------------------

class SystemTies final : public Rml::SystemInterface {
public:
    ~SystemTies() override {
        for (SDL_Cursor *cursor : {hand_, arrow_, text_})
            if (cursor)
                SDL_DestroyCursor(cursor);
    }
    double GetElapsedTime() override { return double(SDL_GetTicksNS()) / 1e9; }
    bool LogMessage(Rml::Log::Type type, const Rml::String &message) override {
        if (type == Rml::Log::LT_ERROR || type == Rml::Log::LT_ASSERT || type == Rml::Log::LT_WARNING)
            std::fprintf(stderr, "[ui] %s\n", message.c_str());
        return true;
    }
    void SetMouseCursor(const Rml::String &name) override {
        SDL_Cursor *&cursor = name == "pointer" ? hand_ : name == "text" ? text_ : arrow_;
        if (!cursor)
            cursor = SDL_CreateSystemCursor(name == "pointer" ? SDL_SYSTEM_CURSOR_POINTER
                                            : name == "text"  ? SDL_SYSTEM_CURSOR_TEXT
                                                              : SDL_SYSTEM_CURSOR_DEFAULT);
        if (cursor)
            SDL_SetCursor(cursor);
    }
    void SetClipboardText(const Rml::String &text) override { SDL_SetClipboardText(text.c_str()); }
    void GetClipboardText(Rml::String &text) override {
        char *got = SDL_GetClipboardText();
        text = got ? got : "";
        SDL_free(got);
    }

private:
    SDL_Cursor *hand_ = nullptr, *arrow_ = nullptr, *text_ = nullptr;
};

class CarriedFiles final : public Rml::FileInterface {
public:
    Rml::FileHandle Open(const Rml::String &path) override {
        const LauncherFile *file = launcher_file(path.c_str());
        if (!file) {
            std::fprintf(stderr, "[launcher] no carried file %s\n", path.c_str());
            return 0;
        }
        open_.push_back({file, 0});
        return Rml::FileHandle(open_.size());
    }
    void Close(Rml::FileHandle handle) override {
        if (Reading *r = reading(handle))
            r->file = nullptr;
    }
    size_t Read(void *buffer, size_t size, Rml::FileHandle handle) override {
        Reading *r = reading(handle);
        if (!r)
            return 0;
        const size_t n = std::min(size, r->file->size - r->at);
        std::memcpy(buffer, r->file->data + r->at, n);
        r->at += n;
        return n;
    }
    bool Seek(Rml::FileHandle handle, long offset, int origin) override {
        Reading *r = reading(handle);
        if (!r)
            return false;
        const long base = origin == SEEK_SET ? 0 : origin == SEEK_CUR ? long(r->at) : long(r->file->size);
        if (base + offset < 0 || size_t(base + offset) > r->file->size)
            return false;
        r->at = size_t(base + offset);
        return true;
    }
    size_t Tell(Rml::FileHandle handle) override {
        Reading *r = reading(handle);
        return r ? r->at : 0;
    }

private:
    struct Reading {
        const LauncherFile *file;
        size_t at;
    };
    Reading *reading(Rml::FileHandle handle) {
        return handle >= 1 && handle <= open_.size() && open_[handle - 1].file ? &open_[handle - 1] : nullptr;
    }
    std::vector<Reading> open_;
};

// ---- RmlUi's drawing on SDL's renderer ---------------------------------------------------------------------------

class SdlRenderer final : public Rml::RenderInterface {
public:
    // (SDL's software renderer blends textured triangles only with straight alpha: there RmlUi's premultiplied
    // colours and textures are made straight again)
    explicit SdlRenderer(SDL_Renderer *renderer)
        : renderer_(renderer), straight_(std::string_view(SDL_GetRendererName(renderer)) == SDL_SOFTWARE_RENDERER) {
        SDL_SetRenderDrawBlendMode(renderer, blend_mode());
    }
    ~SdlRenderer() override {
        for (auto &[id, texture] : textures_)
            SDL_DestroyTexture(texture);
    }

    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
                                                Rml::Span<const int> indices) override {
        Geometry geometry;
        geometry.xy.reserve(vertices.size() * 2);
        geometry.uv.reserve(vertices.size() * 2);
        for (const Rml::Vertex &v : vertices) {
            geometry.xy.push_back(v.position.x);
            geometry.xy.push_back(v.position.y);
            const float a = v.colour.alpha / 255.0f, unmultiply = straight_ && a > 0.0f ? 1.0f / a : 1.0f;
            geometry.colours.push_back(SDL_FColor{std::min(1.0f, v.colour.red / 255.0f * unmultiply),
                                                  std::min(1.0f, v.colour.green / 255.0f * unmultiply),
                                                  std::min(1.0f, v.colour.blue / 255.0f * unmultiply), a});
            geometry.uv.push_back(v.tex_coord.x);
            geometry.uv.push_back(v.tex_coord.y);
        }
        geometry.indices.assign(indices.begin(), indices.end());
        const uintptr_t id = next_geometry_++;
        geometries_.emplace(id, std::move(geometry));
        return Rml::CompiledGeometryHandle(id);
    }

    void RenderGeometry(Rml::CompiledGeometryHandle handle, Rml::Vector2f translation,
                        Rml::TextureHandle texture_handle) override {
        auto found = geometries_.find(uintptr_t(handle));
        if (found == geometries_.end())
            return;
        Geometry &g = found->second;
        moved_.resize(g.xy.size());
        for (size_t i = 0; i < g.xy.size(); i += 2) {
            moved_[i] = g.xy[i] + translation.x;
            moved_[i + 1] = g.xy[i + 1] + translation.y;
        }
        SDL_Texture *texture = nullptr;
        if (texture_handle) {
            auto t = textures_.find(uintptr_t(texture_handle));
            if (t == textures_.end())
                return;
            texture = t->second;
        }
        if (!SDL_RenderGeometryRaw(renderer_, texture, moved_.data(), sizeof(float) * 2, g.colours.data(),
                                   sizeof(SDL_FColor), g.uv.data(), sizeof(float) * 2, int(g.colours.size()),
                                   g.indices.data(), int(g.indices.size()), sizeof(int)))
            std::fprintf(stderr, "[launcher] drawing the window: %s\n", SDL_GetError());
    }

    void ReleaseGeometry(Rml::CompiledGeometryHandle handle) override { geometries_.erase(uintptr_t(handle)); }

    Rml::TextureHandle LoadTexture(Rml::Vector2i &dimensions, const Rml::String &source) override {
        std::string_view name = source;
        while (!name.empty() && (name.front() == '/' || name.front() == '.'))
            name.remove_prefix(1);
        std::vector<std::uint8_t> rgba;
        int width = 0, height = 0;
        if (std::optional<FontImage> font = pixel_font_atlas(name)) {
            width = font->width;
            height = font->height;
            rgba = std::move(font->rgba);
        } else if (name.substr(0, std::string_view(art_prefix).size()) == art_prefix) {
            static const player_menu::Vram no_disc; // (the drawn pictures need none: game_art.h)
            std::optional<player_menu::ArtImage> art =
                player_menu::cut_game_art(no_disc, name.substr(std::string_view(art_prefix).size()));
            if (!art)
                return 0;
            width = art->width;
            height = art->height;
            rgba = std::move(art->rgba);
        } else {
            std::fprintf(stderr, "[launcher] no picture %s\n", source.c_str());
            return 0;
        }
        for (size_t i = 0; i + 3 < rgba.size(); i += 4) { // (RmlUi draws premultiplied)
            for (int c = 0; c < 3; c++)
                rgba[i + size_t(c)] = std::uint8_t(rgba[i + size_t(c)] * rgba[i + 3] / 255);
        }
        dimensions = Rml::Vector2i(width, height);
        return make_texture(rgba.data(), width, height);
    }

    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i dimensions) override {
        return make_texture(source.data(), dimensions.x, dimensions.y);
    }

    void ReleaseTexture(Rml::TextureHandle handle) override {
        auto found = textures_.find(uintptr_t(handle));
        if (found == textures_.end())
            return;
        SDL_DestroyTexture(found->second);
        textures_.erase(found);
    }

    void EnableScissorRegion(bool enable) override {
        clipping_ = enable;
        apply_clip();
    }
    void SetScissorRegion(Rml::Rectanglei region) override {
        clip_ = SDL_Rect{region.Left(), region.Top(), region.Width(), region.Height()};
        apply_clip();
    }

private:
    struct Geometry {
        std::vector<float> xy, uv;
        std::vector<SDL_FColor> colours;
        std::vector<int> indices;
    };

    SDL_BlendMode blend_mode() const {
        return straight_ ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_BLEND_PREMULTIPLIED;
    }

    Rml::TextureHandle make_texture(const std::uint8_t *premultiplied, int width, int height) {
        const std::uint8_t *rgba = premultiplied;
        std::vector<std::uint8_t> unmultiplied;
        if (straight_) {
            unmultiplied.assign(premultiplied, premultiplied + size_t(width) * size_t(height) * 4);
            for (size_t i = 0; i < unmultiplied.size(); i += 4)
                if (const int a = unmultiplied[i + 3]; a != 0)
                    for (size_t c = 0; c < 3; c++)
                        unmultiplied[i + c] = std::uint8_t(std::min(255, unmultiplied[i + c] * 255 / a));
            rgba = unmultiplied.data();
        }
        SDL_Texture *texture =
            SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, width, height);
        if (!texture || !SDL_UpdateTexture(texture, nullptr, rgba, width * 4) ||
            !SDL_SetTextureBlendMode(texture, blend_mode())) {
            std::fprintf(stderr, "[launcher] a texture of the window: %s\n", SDL_GetError());
            if (texture)
                SDL_DestroyTexture(texture);
            return 0;
        }
        // (the heading font is drawn texel for texel: nearest keeps it sharp; Cabin's glyphs are too)
        SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
        const uintptr_t id = next_texture_++;
        textures_.emplace(id, texture);
        return Rml::TextureHandle(id);
    }

    void apply_clip() { SDL_SetRenderClipRect(renderer_, clipping_ ? &clip_ : nullptr); }

    SDL_Renderer *renderer_;
    bool straight_; // (the software renderer: straight alpha)
    std::unordered_map<uintptr_t, Geometry> geometries_;
    uintptr_t next_geometry_ = 1;
    std::unordered_map<uintptr_t, SDL_Texture *> textures_;
    uintptr_t next_texture_ = 1;
    std::vector<float> moved_;
    bool clipping_ = false;
    SDL_Rect clip_{};
};

// ---- Input -------------------------------------------------------------------------------------------------------

Rml::Input::KeyIdentifier rml_key(SDL_Keycode key) {
    struct Key {
        SDL_Keycode sdl;
        Rml::Input::KeyIdentifier rml;
    };
    static const Key keys[] = {
        {SDLK_BACKSPACE, Rml::Input::KI_BACK}, {SDLK_DELETE, Rml::Input::KI_DELETE}, {SDLK_LEFT, Rml::Input::KI_LEFT},
        {SDLK_RIGHT, Rml::Input::KI_RIGHT},    {SDLK_UP, Rml::Input::KI_UP},         {SDLK_DOWN, Rml::Input::KI_DOWN},
        {SDLK_HOME, Rml::Input::KI_HOME},      {SDLK_END, Rml::Input::KI_END},       {SDLK_RETURN, Rml::Input::KI_RETURN},
        {SDLK_KP_ENTER, Rml::Input::KI_RETURN}, {SDLK_TAB, Rml::Input::KI_TAB},      {SDLK_ESCAPE, Rml::Input::KI_ESCAPE},
        {SDLK_A, Rml::Input::KI_A},            {SDLK_C, Rml::Input::KI_C},           {SDLK_V, Rml::Input::KI_V},
        {SDLK_X, Rml::Input::KI_X},            {SDLK_Z, Rml::Input::KI_Z},
    };
    for (const Key &k : keys)
        if (k.sdl == key)
            return k.rml;
    return Rml::Input::KI_UNKNOWN;
}

int rml_modifiers(SDL_Keymod mod) {
    int out = 0;
    if (mod & SDL_KMOD_CTRL)
        out |= Rml::Input::KM_CTRL;
    if (mod & SDL_KMOD_SHIFT)
        out |= Rml::Input::KM_SHIFT;
    if (mod & SDL_KMOD_ALT)
        out |= Rml::Input::KM_ALT;
    return out;
}

std::string attribute_up(Rml::Element *element, const char *name) {
    for (; element != nullptr; element = element->GetParentNode())
        if (const Rml::Variant *value = element->GetAttribute(name))
            return value->Get<Rml::String>();
    return {};
}

// Clicks on data-action elements, and Enter in data-enter fields, as the frame's actions
class Actions final : public Rml::EventListener {
public:
    void ProcessEvent(Rml::Event &event) override {
        Rml::Element *target = event.GetTargetElement();
        if (event.GetId() == Rml::EventId::Click) {
            if (std::string action = attribute_up(target, "data-action"); !action.empty())
                taken_.push_back(std::move(action));
            return;
        }
        if (event.GetId() == Rml::EventId::Keydown &&
            event.GetParameter<int>("key_identifier", 0) == Rml::Input::KI_RETURN) {
            if (std::string action = attribute_up(target, "data-enter"); !action.empty())
                taken_.push_back(std::move(action));
        }
    }
    void clear() { taken_.clear(); }
    bool take(std::string_view action) {
        const auto found = std::find(taken_.begin(), taken_.end(), action);
        if (found == taken_.end())
            return false;
        taken_.erase(found);
        return true;
    }

private:
    std::vector<std::string> taken_;
};

// Written by SDL's callback, on whatever thread SDL calls it; read on the main thread. SDL keeps the filters'
// pointers until it calls back, so they live here, which lives that long.
struct ChooserAnswer {
    std::mutex mutex;
    bool open = false;
    bool failed = false;
    std::optional<std::filesystem::path> file;
    std::string what, all_files, extensions;
    std::array<SDL_DialogFileFilter, 2> filters{};
};

void chooser_done(void *answer, const char *const *files, int) {
    const std::unique_ptr<std::shared_ptr<ChooserAnswer>> kept(static_cast<std::shared_ptr<ChooserAnswer> *>(answer));
    const std::lock_guard lock((*kept)->mutex);
    (*kept)->open = false;
    if (!files) {
        std::fprintf(stderr, "[launcher] the system's file chooser: %s\n", SDL_GetError());
        (*kept)->failed = true;
    } else if (files[0]) {
        (*kept)->file = std::filesystem::path(reinterpret_cast<const char8_t *>(files[0]));
    }
}

} // namespace

struct Window::State {
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    std::unique_ptr<SdlRenderer> drawing;
    SystemTies system;
    CarriedFiles files;
    LauncherFonts fonts;
    bool rml_started = false;
    Rml::Context *context = nullptr;
    Actions actions;
    std::map<std::string, Rml::ElementDocument *, std::less<>> pages;
    Rml::ElementDocument *page = nullptr;
    std::string page_name;
    std::unordered_map<std::string, std::string> given; // "page|id|kind": what each part was last given
    int frames_drawn = 0;
    bool file_over = false;
    std::optional<std::filesystem::path> dropped;
    std::shared_ptr<ChooserAnswer> chooser = std::make_shared<ChooserAnswer>();

    ~State() {
        if (rml_started)
            Rml::Shutdown(); // (lets go of RmlUi's textures while the renderer is still there)
        drawing.reset();
        if (renderer)
            SDL_DestroyRenderer(renderer);
        if (window) {
            SDL_StopTextInput(window);
            SDL_DestroyWindow(window);
        }
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }

    Rml::Element *part(std::string_view id) {
        return page ? page->GetElementById(Rml::String(id)) : nullptr;
    }
    // true when `value` differs from what this part was last given (and now it has been)
    bool changed(std::string_view id, const char *kind, std::string_view value) {
        std::string key = page_name + "|" + std::string(id) + "|" + kind;
        auto found = given.find(key);
        if (found != given.end() && found->second == value)
            return false;
        given[key] = std::string(value);
        return true;
    }
    void process(const SDL_Event &event);
};

std::unique_ptr<Window> Window::open(const char *title) {
    SDL_SetHint(SDL_HINT_APP_ID, "zeptar"); // (the desktop entry's name: Wayland desktops take the icon from it)
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "[launcher] no window: %s\n", SDL_GetError());
        return nullptr;
    }
    auto state = std::make_unique<State>();
    const float scale = display_scale();
    state->window = SDL_CreateWindow(title, int(width_dp * scale), int(height_dp * scale),
                                     SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                                         (shooting() ? SDL_WINDOW_HIDDEN : 0)); // (a picture: never on the desktop)
    if (!state->window) {
        std::fprintf(stderr, "[launcher] no window: %s\n", SDL_GetError());
        return nullptr;
    }
    (void)port_window_icon_set(state->window); // (none before the first disc: the desktop entry's, or none)
    SDL_SetWindowMinimumSize(state->window, 720, 520);
    state->renderer = SDL_CreateRenderer(state->window, nullptr);
    if (!state->renderer)
        state->renderer = SDL_CreateRenderer(state->window, SDL_SOFTWARE_RENDERER);
    if (!state->renderer) {
        std::fprintf(stderr, "[launcher] nothing to draw the window with: %s\n", SDL_GetError());
        return nullptr;
    }
    std::printf("[launcher] drawing with SDL's %s renderer\n", SDL_GetRendererName(state->renderer));
    if (!SDL_SetRenderVSync(state->renderer, 1))
        std::fprintf(stderr, "[launcher] no vsync for the window: %s\n", SDL_GetError());
    if (!SDL_StartTextInput(state->window))
        std::fprintf(stderr, "[launcher] no text input: %s\n", SDL_GetError());
    state->drawing = std::make_unique<SdlRenderer>(state->renderer);
    Rml::SetSystemInterface(&state->system);
    Rml::SetFileInterface(&state->files);
    Rml::SetRenderInterface(state->drawing.get());
    Rml::SetFontEngineInterface(&state->fonts);
    if (!Rml::Initialise()) {
        std::fprintf(stderr, "[launcher] RmlUi did not start\n");
        return nullptr;
    }
    state->rml_started = true;
    int width = 0, height = 0;
    SDL_GetWindowSizeInPixels(state->window, &width, &height);
    state->context = Rml::CreateContext("launcher", Rml::Vector2i(std::max(width, 1), std::max(height, 1)));
    if (!state->context) {
        std::fprintf(stderr, "[launcher] RmlUi's context did not start\n");
        return nullptr;
    }
    return std::unique_ptr<Window>(new Window(std::move(state)));
}

Window::Window(std::unique_ptr<State> state) : state_(std::move(state)) {}

Window::~Window() = default;

void Window::State::process(const SDL_Event &event) {
    const float density = std::max(SDL_GetWindowPixelDensity(window), 1.0f); // (pointer events are in points)
    switch (event.type) {
    case SDL_EVENT_MOUSE_MOTION:
        context->ProcessMouseMove(int(event.motion.x * density), int(event.motion.y * density), 0);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        context->ProcessMouseMove(int(event.button.x * density), int(event.button.y * density), 0);
        const int button = event.button.button == SDL_BUTTON_LEFT ? 0 : event.button.button == SDL_BUTTON_RIGHT ? 1 : 2;
        if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN)
            context->ProcessMouseButtonDown(button, 0);
        else
            context->ProcessMouseButtonUp(button, 0);
        break;
    }
    case SDL_EVENT_MOUSE_WHEEL:
        context->ProcessMouseWheel(Rml::Vector2f(-event.wheel.x, -event.wheel.y), 0);
        break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        context->ProcessMouseLeave();
        break;
    case SDL_EVENT_KEY_DOWN:
        context->ProcessKeyDown(rml_key(event.key.key), rml_modifiers(event.key.mod));
        break;
    case SDL_EVENT_KEY_UP:
        context->ProcessKeyUp(rml_key(event.key.key), rml_modifiers(event.key.mod));
        break;
    case SDL_EVENT_TEXT_INPUT:
        context->ProcessTextInput(Rml::String(event.text.text));
        break;
    // a drag over the window: begun, moving, then dropped or gone (complete)
    case SDL_EVENT_DROP_BEGIN:
    case SDL_EVENT_DROP_POSITION:
        file_over = true;
        break;
    case SDL_EVENT_DROP_FILE:
        file_over = false;
        if (event.drop.data && !dropped)
            dropped = std::filesystem::path(reinterpret_cast<const char8_t *>(event.drop.data)); // (the first of several)
        break;
    case SDL_EVENT_DROP_COMPLETE:
        file_over = false;
        break;
    default:
        break;
    }
}

bool Window::begin_frame() {
    State &s = *state_;
    s.actions.clear();
    SDL_Event event;
    bool open = true;
    if (SDL_WaitEventTimeout(&event, idle_wait_ms)) {
        do {
            if (event.type == SDL_EVENT_QUIT ||
                (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && event.window.windowID == SDL_GetWindowID(s.window)))
                open = false;
            else
                s.process(event);
        } while (SDL_PollEvent(&event));
    }
    return open;
}

void Window::end_frame() {
    State &s = *state_;
    int width = 0, height = 0;
    if (!SDL_GetWindowSizeInPixels(s.window, &width, &height) || width <= 0 || height <= 0)
        return; // (minimised)
    const float dp = SDL_GetWindowDisplayScale(s.window);
    s.context->SetDimensions(Rml::Vector2i(width, height));
    s.context->SetDensityIndependentPixelRatio(dp > 0.0f ? dp : 1.0f);
    s.context->Update();
    SDL_SetRenderClipRect(s.renderer, nullptr);
    SDL_SetRenderDrawColor(s.renderer, 8, 9, 11, 255); // (launcher.rcss: the window's edge)
    SDL_RenderClear(s.renderer);
    s.context->Render();
    SDL_SetRenderClipRect(s.renderer, nullptr);
    save_shot(s.renderer, s.page_name, ++s.frames_drawn);
    SDL_RenderPresent(s.renderer);
}

namespace {
// Every text in `element` in the menus' language, with the places its lines may end (port/ui/text_fonts.h)
void put_in_menu_language(Rml::Element &element) {
    if (auto *text = dynamic_cast<Rml::ElementText *>(&element)) {
        const Rml::String english = Rml::StringUtilities::StripWhitespace(text->GetText());
        const std::string shown = ui_text::shown(english);
        if (shown != english)
            text->SetText(with_line_breaks(shown));
        return;
    }
    for (int i = 0; i < element.GetNumChildren(); ++i)
        put_in_menu_language(*element.GetChild(i));
}
} // namespace

void Window::show_page(std::string_view document) {
    State &s = *state_;
    if (s.page_name == document)
        return;
    auto found = s.pages.find(document);
    if (found == s.pages.end()) {
        Rml::ElementDocument *loaded = s.context->LoadDocument(Rml::String(document));
        if (!loaded) {
            std::fprintf(stderr, "[launcher] the page %.*s did not load\n", int(document.size()), document.data());
            return;
        }
        if (port_menu_language() == PORT_LANGUAGE_JAPANESE)
            put_in_menu_language(*loaded);
        loaded->AddEventListener(Rml::EventId::Click, &s.actions);
        loaded->AddEventListener(Rml::EventId::Keydown, &s.actions);
        found = s.pages.emplace(std::string(document), loaded).first;
    }
    if (s.page)
        s.page->Hide();
    s.page = found->second;
    s.page->Show();
    s.page_name = std::string(document);
    s.frames_drawn = 0; // (ZEPTAR_LAUNCHER_SHOT counts each page's frames)
}

void Window::set_rml(std::string_view id, std::string_view rml) {
    Rml::Element *element = state_->part(id);
    if (!element || !state_->changed(id, "rml", rml))
        return;
    element->SetInnerRML(Rml::String(rml));
    if (port_menu_language() == PORT_LANGUAGE_JAPANESE)
        put_in_menu_language(*element);
}

void Window::set_text(std::string_view id, std::string_view text) {
    set_rml(id, rml_escaped(text));
}

void Window::set_classes(std::string_view id, std::string_view classes) {
    Rml::Element *element = state_->part(id);
    if (element && state_->changed(id, "class", classes))
        element->SetClassNames(Rml::String(classes));
}

std::string Window::field(std::string_view id) const {
    auto *control = dynamic_cast<Rml::ElementFormControl *>(state_->part(id));
    return control ? control->GetValue() : std::string();
}

void Window::set_field(std::string_view id, std::string_view value) {
    if (auto *control = dynamic_cast<Rml::ElementFormControl *>(state_->part(id)))
        control->SetValue(Rml::String(value));
}

bool Window::take_action(std::string_view action) {
    return state_->actions.take(action);
}

void Window::choose_file(const char *what, const char *extensions) {
    std::shared_ptr<ChooserAnswer> &chooser = state_->chooser;
    {
        const std::lock_guard lock(chooser->mutex);
        if (chooser->open)
            return;
        chooser->open = true;
        chooser->what = ui_text::shown(what);
        chooser->all_files = ui_text::shown("All files");
        chooser->extensions = extensions;
        chooser->filters[0] = SDL_DialogFileFilter{chooser->what.c_str(), chooser->extensions.c_str()};
        chooser->filters[1] = SDL_DialogFileFilter{chooser->all_files.c_str(), "*"};
    }
    // (unlocked: where SDL answers at once, on this thread, its callback takes the lock.) SDL holds a copy of the
    // shared answer, which chooser_done gives up; if it never calls back, that copy lasts to the end.
    auto for_sdl = std::make_unique<std::shared_ptr<ChooserAnswer>>(chooser);
    SDL_ShowOpenFileDialog(&chooser_done, for_sdl.release(), state_->window, chooser->filters.data(),
                           int(chooser->filters.size()), nullptr, false);
}

bool Window::choosing_file() const {
    const std::lock_guard lock(state_->chooser->mutex);
    return state_->chooser->open;
}

bool Window::take_chooser_failure() {
    const std::lock_guard lock(state_->chooser->mutex);
    return std::exchange(state_->chooser->failed, false);
}

bool Window::file_over() const {
    return state_->file_over;
}

std::optional<std::filesystem::path> Window::take_file() {
    if (state_->dropped)
        return std::exchange(state_->dropped, std::nullopt);
    const std::lock_guard lock(state_->chooser->mutex);
    return std::exchange(state_->chooser->file, std::nullopt);
}

void open_folder(const std::string &folder) {
    std::string url = "file://";
#ifdef _WIN32
    url += '/';
#endif
    for (char c : folder) {
        if (c == '\\')
            url += '/';
        else if (c == ' ')
            url += "%20";
        else if (c == '%')
            url += "%25";
        else if (c == '#')
            url += "%23";
        else
            url += c;
    }
    if (!SDL_OpenURL(url.c_str()))
        std::fprintf(stderr, "[launcher] cannot open %s: %s\n", url.c_str(), SDL_GetError());
}

} // namespace launcher
