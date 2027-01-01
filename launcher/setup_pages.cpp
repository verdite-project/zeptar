// The setup's pages (setup_pages.h)
#include "setup_pages.h"

#include "undub.h"

#include "window.h"

#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace launcher {
namespace {

// The work a page waits on (#working: what is being done, a bar), as one of the game's commands
constexpr std::string_view working_rml = R"(
<div id="working" class="column hidden">
	<h2 id="doing"></h2>
	<div class="bar" id="bar"></div>
</div>
)";

class PageWork {
public:
    enum class State { idle, running, done, failed };

    void start(std::vector<std::string> args) {
        command_ = GameCommand::start(args);
        error_ = command_ ? "" : "Zeptar could not be found. Reinstall Zeptar.";
    }
    [[nodiscard]] bool running() const { return command_ != nullptr; }
    [[nodiscard]] const std::string &error() const { return error_; }

    // A frame: its progress shown, and, once it has ended, done or failed (error() says why)
    State draw(Window &window) {
        if (!command_)
            return State::idle;
        const bool still = command_->poll();
        show(window);
        if (still)
            return State::running;
        const CommandReport report = command_->report();
        const int code = command_->exit_code().value_or(1);
        command_.reset();
        if (code == 0 && report.first("done"))
            return State::done;
        error_ = report.first("error").value_or("The game exited abruptly (exit code " + std::to_string(code) +
                                                 "). Run the launcher from a terminal to see the output.");
        return State::failed;
    }

private:
    void show(Window &window) {
        said_ = command_->report();
        const std::optional<Progress> &progress = said_.progress();
        window.set_text("doing", progress ? progress->doing : "Starting");
        const int percent = static_cast<int>((progress ? progress->done : 0.0f) * 100.0f);
        window.set_rml("bar", "<div style=\"width: " + std::to_string(percent) + "%\"></div>");
    }

    std::unique_ptr<GameCommand> command_;
    CommandReport said_;
    std::string error_;
};

void show_working(Window &window, bool working) {
    window.set_classes("ask", working ? "column hidden" : "column");
    window.set_classes("working", working ? "column" : "column hidden");
}

// The game's data now; the old answer stands when the game cannot say
void refresh(DataStatus &status) {
    if (std::optional<DataStatus> now = read_data_status())
        status = std::move(*now);
}

// ---- The disc ----------------------------------------------------------------------------------------------------

constexpr const char *drop_sub = "or click to find it: .bin/.cue or .iso";

const std::string disc_page_rml = std::string(R"(
<div id="ask" class="column">
	<div id="drop" data-action="choose-disc">
		<div class="disc"><div></div></div>
		<h2 id="drop-heading"></h2>
		<p id="drop-sub" class="dim"></p>
	</div>
	<p id="requires"></p>
	<p id="disc-error" class="error"></p>
	<div id="path-row" class="row hidden">
		<input id="path" type="text" data-enter="use-path"/>
		<span class="button" data-action="use-path">Use this</span>
	</div>
	<div class="buttons">
		<span id="cancel" class="button hidden" data-action="cancel">Cancel</span>
	</div>
</div>
)") + std::string(working_rml);

// What a disc page asks for
struct DiscAsked {
    const char *name;
    const char *heading;
    const char *formats;
    const char *requires_text;
    const char *check; // the game's command that checks and remembers it
};

constexpr DiscAsked game_disc = {
    "DISC", "Drop your disc here", drop_sub,
    "Requires a disc image of Shadow Tower: SLUS-00863 (North America) or SLPS-01420 (Japan).", "--check-disc"};
DiscAsked undub_disc(const DataStatus &status) {
    const UndubWords &words = undub_words(status.disc_language);
    return {words.page_name, words.drop, "or click to find it: .bin/.cue", words.requires_text, "--check-voice-disc"};
}

class DiscPage final : public SetupPage {
public:
    enum class When { first_start, later };

    DiscPage(DataStatus &status, const DiscAsked &asked, When when, std::string first_disc)
        : status_(status), asked_(asked), when_(when), first_disc_(std::move(first_disc)) {
        if (when_ == When::first_start && !status_.disc.empty() && !status_.disc_ok)
            error_ = "The disc was moved, deleted or damaged. Choose the disc again.";
    }

    const char *name() const override { return asked_.name; }
    bool before_game_setup() const override { return when_ == When::first_start; }

    PageAnswer draw(Window &window) override {
        if (done_)
            return PageAnswer::next;
        window.set_rml("page", disc_page_rml);
        if (work_.running())
            return draw_working(window);
        if (!first_disc_.empty()) {
            check(window, std::exchange(first_disc_, std::string()));
            return PageAnswer::stay;
        }
        const bool choosing = window.choosing_file();
        if (when_ == When::later && window.take_action("cancel") && !choosing)
            return PageAnswer::next;
        if (std::optional<std::string> disc = take_disc(window, choosing)) {
            check(window, *disc);
            return PageAnswer::stay;
        }
        show_asking(window, choosing);
        return PageAnswer::stay;
    }

private:
    // The disc the player gave this frame: dropped, chosen or typed
    std::optional<std::string> take_disc(Window &window, bool choosing) {
        if (window.take_chooser_failure()) {
            typing_ = true;
            error_ = "No file chooser available. Type the disc's path instead.";
        }
        if (std::optional<std::filesystem::path> given = window.take_file())
            return utf8(*given);
        if (window.take_action("choose-disc") && !choosing)
            window.choose_file("Shadow Tower disc image", "cue;bin;iso;CUE;BIN;ISO");
        if (window.take_action("use-path") && !window.field("path").empty())
            return window.field("path");
        return std::nullopt;
    }

    void check(Window &window, const std::string &disc) {
        window.set_field("path", disc); // (kept to fix, should the player type it instead)
        std::printf("[launcher] checking the disc %s\n", disc.c_str());
        work_.start({asked_.check, disc});
        error_ = work_.error();
        show_working(window, work_.running());
    }

    PageAnswer draw_working(Window &window) {
        const PageWork::State state = work_.draw(window);
        if (state == PageWork::State::running)
            return PageAnswer::stay;
        show_working(window, false);
        if (state == PageWork::State::failed) {
            error_ = work_.error();
            show_asking(window, false);
            return PageAnswer::stay;
        }
        refresh(status_);
        done_ = status_.ready();
        if (!done_)
            error_ = "Error loading disc. Choose the disc again.";
        return done_ ? PageAnswer::next : PageAnswer::stay;
    }

    void show_asking(Window &window, bool choosing) {
        const bool over = window.file_over();
        window.set_classes("drop", over ? "over" : choosing ? "choosing" : "");
        window.set_text("drop-heading", over ? "Let go to use it" : choosing ? "Choosing..." : asked_.heading);
        window.set_text("drop-sub", choosing ? "in the window that opened" : asked_.formats);
        window.set_text("requires", asked_.requires_text);
        window.set_text("disc-error", error_);
        window.set_classes("path-row", typing_ ? "row" : "row hidden");
        window.set_classes("cancel", when_ == When::later ? "button" : "button hidden");
    }

    DataStatus &status_;
    DiscAsked asked_;
    When when_;
    std::string first_disc_;
    PageWork work_;
    std::string error_;
    bool typing_ = false;
    bool done_ = false;
};

} // namespace

std::unique_ptr<SetupPage> make_disc_page(DataStatus &status, std::string first_disc) {
    return std::make_unique<DiscPage>(status, game_disc, DiscPage::When::first_start, std::move(first_disc));
}

std::unique_ptr<SetupPage> make_change_disc_page(DataStatus &status) {
    return std::make_unique<DiscPage>(status, game_disc, DiscPage::When::later, "");
}

std::unique_ptr<SetupPage> make_voice_disc_page(DataStatus &status) {
    return std::make_unique<DiscPage>(status, undub_disc(status), DiscPage::When::later, "");
}

} // namespace launcher
