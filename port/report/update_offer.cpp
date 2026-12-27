// The update's offer at the title (port/include/port/update_offer.h)
#include <cstdlib>
#include <string>

#include <port/mod_pages.h>
#include <port/update_notice.h>
#include <port/update_offer.h>

extern "C" void port_log(const char *format, ...) __attribute__((format(printf, 1, 2)));

namespace {

enum Choice { choice_update, choice_skip, choice_later }; // in the page's order

struct Offer {
    bool title_waits = false; // the title was on the screen at this vblank
    bool made = false;
    int page = 0; // the page that waits for its answer (port/include/port/mod_pages.h), 0 none
};

Offer offer;

bool offered_by_launcher(const std::string &tag) {
    const char *offered = std::getenv("ZEPTAR_UPDATE_OFFERED");
    return offered != nullptr && tag == offered;
}

void ask(const std::string &tag) {
    const bool installs = port_update_by_launcher() != 0;
    const std::string title = "Zeptar " + tag + " is available";
    const std::string words = std::string("You have ") + port_update_version() + ".\n" +
                              (installs ? "Updating restarts the game. Settings and saves are kept."
                                        : "Download opens the release's page in your browser.");
    const std::string choices = std::string(installs ? "Update" : "Download") + "\nSkip This Version\nLater";
    offer.made = true;
    offer.page = port_mod_pages_add_box(title.c_str(), words.c_str(), choices.c_str());
    port_log("[update] %s offered at the title\n", tag.c_str());
}

void take_answer() {
    int choice = PORT_MOD_PAGE_CLOSED;
    if (offer.page == 0 || !port_mod_pages_take_answer_of(offer.page, &choice)) {
        return;
    }
    offer.page = 0;
    if (choice == choice_update) {
        port_update_start();
    } else if (choice == choice_skip) {
        port_update_skip();
    } else {
        port_log("[update] later\n");
    }
}

} // namespace

extern "C" void port_update_offer_title(void) {
    offer.title_waits = true;
}

extern "C" void port_update_offer_vblank(void) {
    const bool title_waits = offer.title_waits;
    offer.title_waits = false;
    take_answer();
    if (!title_waits || offer.made) {
        return;
    }
    const std::string tag = port_update_newer();
    if (!tag.empty() && !offered_by_launcher(tag)) {
        ask(tag);
    }
}

extern "C" int port_update_offer_made(void) {
    return offer.made ? 1 : 0;
}
