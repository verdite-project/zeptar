// The first start's setup (docs/LAUNCHER.md): a row of pages under the ZEPTAR title, one at a time. The disc is the
// only page (setup_pages.h); the game's own SETUP (presets, controls, display) follows in the game. The flow knows only the order; each page
// knows what it asks and where it keeps the answer. From Verdite1's launcher/setup_flow.h. Main thread.
#pragma once

#include <cstddef>
#include <memory>
#include <vector>

namespace launcher {

class Window;

enum class PageAnswer {
    stay, // still asking
    next, // answered, or nothing to ask: on to the page after
};

class SetupPage {
public:
    virtual ~SetupPage() = default;
    // Its name in the sidebar and the heading ("DISC")
    [[nodiscard]] virtual const char *name() const = 0;
    // The game's own SETUP follows it (the first start)
    [[nodiscard]] virtual bool before_game_setup() const = 0;
    // A frame of the page, in the window's #page under the logo.
    virtual PageAnswer draw(Window &window) = 0;
};

class SetupFlow {
public:
    explicit SetupFlow(std::vector<std::unique_ptr<SetupPage>> pages);

    // Every page answered (at once when there are none).
    [[nodiscard]] bool finished() const { return at_ >= pages_.size(); }
    // The page shown; only while not finished.
    [[nodiscard]] SetupPage &page() { return *pages_[at_]; }
    [[nodiscard]] std::size_t page_number() const { return at_; } // from 0
    [[nodiscard]] std::size_t page_count() const { return pages_.size(); }

    void answer(PageAnswer answer);

private:
    std::vector<std::unique_ptr<SetupPage>> pages_;
    std::size_t at_ = 0;
};

} // namespace launcher
