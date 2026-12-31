// The launcher's window: SDL3 with RmlUi (the F1 menu's UI library), drawn by SDL's own
// renderer (no Vulkan or OpenGL of the game's, so it opens where the game's GPU needs cannot be met). Its pages are
// documents carried in the launcher (launcher/res/*.rml, in the menu's look: launcher.rcss); a screen shows one page,
// fills its parts by their ids, and asks for the buttons pressed (data-action). It takes files the player gives it:
// dropped on it, or chosen in the system's own file chooser. From Verdite1's launcher/window.h. Main thread.
#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace launcher {

class Window {
public:
    // Nothing, with the reason in the log, if SDL or the interface cannot start.
    static std::unique_ptr<Window> open(const char *title);
    ~Window();
    Window(const Window &) = delete;
    Window &operator=(const Window &) = delete;

    // Starts a frame: the player's input since the last one (presses become actions). It waits up to a tenth of a
    // second for input, so an idle window costs nothing. False once the player closed the window.
    [[nodiscard]] bool begin_frame();
    // Lays the page out and draws it.
    void end_frame();

    // The page shown: a document of launcher/res/ ("setup.rml"), loaded the first time and kept.
    void show_page(std::string_view document);
    // A part of the page shown, by its id: its inner RML, its text (escaped) or its classes. A part the page does
    // not have is left alone. English is given, and shown in the menus' language (port/include/port/ui_text.h).
    void set_rml(std::string_view id, std::string_view rml);
    void set_text(std::string_view id, std::string_view text);
    void set_classes(std::string_view id, std::string_view classes);
    // A text field's value (an <input> by its id), and setting it.
    [[nodiscard]] std::string field(std::string_view id) const;
    void set_field(std::string_view id, std::string_view value);

    // True once if the player pressed an element whose data-action (its own or a parent's) is `action` this frame,
    // or pressed Enter in a text field whose data-enter is `action`.
    [[nodiscard]] bool take_action(std::string_view action);

    // Opens the system's file chooser over the window and returns at once; the file comes from take_file.
    // `what` names the filter ("Shadow Tower disc image"), `extensions` its extensions ("cue;bin;iso;chd").
    void choose_file(const char *what, const char *extensions);
    [[nodiscard]] bool choosing_file() const;
    // True once after the system's chooser could not open (none on this desktop).
    [[nodiscard]] bool take_chooser_failure();
    // True while the player drags a file over the window.
    [[nodiscard]] bool file_over() const;
    // The file dropped on the window or chosen since the last call, once.
    [[nodiscard]] std::optional<std::filesystem::path> take_file();

    struct State; // window.cpp: SDL, the interface, the pages, the chooser

private:
    explicit Window(std::unique_ptr<State> state);
    std::unique_ptr<State> state_;
};

// A folder (UTF-8) in the system's file browser; the reason logged if it cannot open.
void open_folder(const std::string &folder);

} // namespace launcher
