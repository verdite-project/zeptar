// The problem report's parts (port/report/): names taken out of texts, the issue link and its length, a log's start
// and end, a zip that reads back as it was written, a bundle's redaction (Citadel's tests, from Holyland's); and the
// update notice's logic (port/report/update_notice.cpp) on made-up update.json files: newer, the same, older, skipped,
// none, a developer's build, Update with and without the launcher; the title's offer (port/report/update_offer.cpp), once.
// No network, no browser.
//
//   st_report_test FOLDER   (a scratch folder of its own: the data folder of the update checks)
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "pc_facts.hpp"
#include "report_bundle.hpp"
#include "report_text.hpp"
#include "update_request.h"
#include "zip_archive.hpp"

extern "C" {
#include <port/mod_pages.h>
#include <port/update_notice.h>
#include <port/update_offer.h>

void port_log(const char *format, ...) {
    (void)format;
}
int port_report_no_open(void) {
    return 1; // (never a browser in a test)
}
}

namespace fs = std::filesystem;

namespace {

int failed, checked;

void check(const char *what, bool ok) {
    checked++;
    if (!ok)
        failed++;
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
}

void set_env(const char *name, const std::string &value) {
#ifdef _WIN32
    _putenv_s(name, value.empty() ? "" : value.c_str());
#else
    if (value.empty())
        unsetenv(name);
    else
        setenv(name, value.c_str(), 1);
#endif
}

void redaction() {
    const std::vector<report::Redaction> words = {
        {"ann", "<user>", true},
        {"/home/ann", "~", false},
        {"ann-pc", "<computer>", true},
    };
    check("the home folder goes before the user's name in it",
          report::redact("disc /home/ann/games/st.cue", words) == "disc ~/games/st.cue");
    check("a whole word goes", report::redact("user ann logged", words) == "user <user> logged");
    check("a name between dashes goes",
          report::redact("/tmp/-home-x-ann-y", {{"ann", "<user>", true}}) == "/tmp/-home-x-<user>-y");
    check("a name inside another word stays", report::redact("annual planning", words) == "annual planning");
    check("the computer's name, with its dash, as one word",
          report::redact("host ann-pc up", words) == "host <computer> up");
    check("case does not matter", report::redact(R"(C:\Users\ANN)", {{R"(c:\users\ann)", "~", false}}) == "~");
    check("an e-mail address goes", report::redact("mail me: a.b+c@example.org.", {}) == "mail me: <e-mail>.");
    check("an @ that is no address stays", report::redact("at @ vblank 5, x@y", {}) == "at @ vblank 5, x@y");
    check("no words, nothing changes", report::redact("plain text", {}) == "plain text");

    // this PC's own words: the home folder (both slashes on Windows) and the user's name
#ifdef _WIN32
    const char *home = std::getenv("USERPROFILE");
    const char *user = std::getenv("USERNAME");
#else
    const char *home = std::getenv("HOME");
    const char *user = std::getenv("USER");
#endif
    const std::vector<report::Redaction> mine = report::private_words();
    if (home != nullptr && std::string(home).size() > 1) {
        std::string forward = home;
        for (char &c : forward)
            c = c == '\\' ? '/' : c;
        const std::string out = report::redact(std::string("a ") + home + "/zeptar/zeptar.log, b " + forward + "/x", mine);
        check("this PC's home folder goes, either slash",
              out == "a ~/zeptar/zeptar.log, b ~/x" && out.find(home) == std::string::npos);
    }
    if (user != nullptr && user[0] != 0) {
        const std::string out = report::redact(std::string("[menu] ") + user + " played", mine);
        check("this PC's user name goes", out == "[menu] <user> played");
    }
}

void links() {
    check("a Linux folder's link", report::file_link("/a b/c") == "file:///a%20b/c");
    check("a Windows folder's link", report::file_link("C:/Users/x") == "file:///C:/Users/x");
    check("url_encode keeps the unreserved", report::url_encode("a-Z_0.~") == "a-Z_0.~");
    check("url_encode escapes the rest", report::url_encode("a b\n&=\xc3\xa9") == "a%20b%0A%26%3D%C3%A9");
    const std::string url = report::issue_url({"verdite-project/zeptar", "", "", "", "line one\nline two"}, 8000);
    check("Zeptar's form's link",
          url.rfind("https://github.com/verdite-project/zeptar/issues/new?template=report.yml&details=line%20one%0Aline"
                    "%20two&body=",
                    0) == 0);
    check("a plain issue's text too, for when the form is missing",
          url.find("&body=Please%20drag") != std::string::npos &&
              url.find("%60%60%60%0Aline%20one%0Aline%20two") != std::string::npos);
    const std::string where = report::issue_url({"verdite-project/zeptar", "", "", "Area 13 (area 13), at x 1", "d"}, 8000);
    check("Where in the game goes in its box", where.find("&where=Area%2013%20%28area%2013%29%2C%20at%20x%201") !=
                                                   std::string::npos);
    std::string long_details;
    for (int k = 0; k < 2000; k++)
        long_details += "detail line " + std::to_string(k) + "\n";
    const std::string cut = report::issue_url({"o/r", "Title", "what", "map 63", long_details}, 4000);
    check("a long link is cut to fit", cut.size() <= 4000);
    check("the cut keeps the title and what happened",
          cut.find("&title=Title") != std::string::npos && cut.find("&what=what") != std::string::npos);
    check("the cut says so", cut.find(report::url_encode("(cut short")) != std::string::npos);
    check("the plain issue's text goes before the form's boxes",
          cut.find("&body=") == std::string::npos && cut.find("&where=map%2063") != std::string::npos);
    const std::string tiny = report::issue_url({"o/r", "", std::string(3000, 'w'), "", long_details}, 300);
    check("what happened is cut last, and the link still fits", tiny.size() <= 300);
}

void logs() {
    const std::string text = "1\n2\n3\n4\n5\n6\n7\n8\n9\n";
    check("a short text stays whole", report::head_and_tail(text, 3, 100) == text);
    const std::string kept = report::head_and_tail(text, 2, 5);
    check("the head's lines and the tail from a line's start",
          kept.rfind("1\n2\n", 0) == 0 && kept.size() >= 4 && kept.substr(kept.size() - 4) == "8\n9\n");
    check("what was left out is said", kept.find("bytes left out") != std::string::npos);
}

void zips(const fs::path &folder) {
    std::vector<report::ZipEntry> entries = {
        {"README.txt", {'h', 'i', '\n'}},
        {"logs/game.log", {}},
        {"empty.bin", {}},
    };
    for (int k = 0; k < 100000; k++)
        entries[1].data.push_back(std::uint8_t("[render] a line of the log\n"[k % 27]));
    for (int k = 0; k < 5000; k++)
        entries.push_back({}), entries.back().name = "many/" + std::to_string(k), entries.back().data = {std::uint8_t(k)};
    const auto archive = report::zip_archive(entries, 1795000000);
    check("the archive is made", archive.has_value());
    if (!archive)
        return;
    const auto back = report::zip_entries(*archive);
    check("it reads back", back.has_value() && back->size() == entries.size());
    bool same = back.has_value();
    for (size_t k = 0; same && k < entries.size(); k++)
        same = (*back)[k].name == entries[k].name && (*back)[k].data == entries[k].data;
    check("every entry as it was", same);
    std::vector<std::uint8_t> broken = *archive;
    broken[40] ^= 0xFF; // (in the first entry's data or header)
    check("a broken archive is refused", !report::zip_entries(broken).has_value());
    // a copy for other tools (cmake -E tar reads it in cmake/report_check.cmake's way)
    const auto sample = report::zip_archive({{"a.txt", {'a', '\n'}}, {"b/c.txt", std::vector<std::uint8_t>(5000, 'c')}},
                                            1795000000);
    if (sample)
        std::ofstream(folder / "sample.zip", std::ios::binary)
            .write(reinterpret_cast<const char *>(sample->data()), std::streamsize(sample->size()));
}

// A bundle: texts redacted, saves within their budget (not an exact state), written as a zip that reads back
void bundles(const fs::path &root) {
    const fs::path folder = root / "bundle";
    std::error_code error;
    fs::remove_all(folder, error);
    fs::create_directories(folder / "saves");
    std::ofstream(folder / "saves" / "q0.stquick", std::ios::binary) << "save a";
    std::ofstream(folder / "saves" / "q0.ststate", std::ios::binary) << "exact state";
    std::ofstream(folder / "saves" / "q0.stthumb", std::ios::binary) << "thumbnail";
    fs::create_directories(folder / "slot01" / "quick");
    fs::create_directories(folder / "slot01" / "saves");
    std::ofstream(folder / "slot01" / "quick" / "q2.stquick", std::ios::binary) << "quick";
    std::ofstream(folder / "slot01" / "saves" / "s0001.stsave", std::ios::binary) << "manual";
    std::ofstream(folder / "saves" / "big.stquick", std::ios::binary) << std::string(9u << 20, 'x');
    std::ofstream(folder / "log.txt", std::ios::binary) << "line from /home/ann\n";
    report::ReportBundle bundle({{"/home/ann", "~", false}});
    bundle.add_text("t.txt", "at /home/ann/x");
    check("a log is read", bundle.add_log("logs/log.txt", folder / "log.txt", 10, 100));
    check("a missing log says so", !bundle.add_log("logs/none.txt", folder / "none.txt", 10, 100));
    bundle.add_save_folder("saves/", folder / "saves");
    bundle.add_save_slot(folder / "slot01");
    bundle.add_save_slot(folder / "no such slot");
    const auto zip = bundle.write(folder / "out", "r");
    check("the bundle is written", zip.has_value() && fs::exists(*zip) && !fs::exists(folder / "out" / "r.zip.tmp"));
    if (!zip)
        return;
    std::ifstream in(*zip, std::ios::binary);
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto entries = report::zip_entries(bytes);
    bool text = false, log = false, save = false, big = false, state = false, quick = false, manual = false;
    for (const report::ZipEntry &e : entries.value_or(std::vector<report::ZipEntry>{})) {
        const std::string body(e.data.begin(), e.data.end());
        text = text || (e.name == "t.txt" && body == "at ~/x");
        log = log || (e.name == "logs/log.txt" && body == "line from ~\n");
        save = save || (e.name == "saves/q0.stquick" && body == "save a");
        big = big || e.name == "saves/big.stquick";
        state = state || e.name == "saves/q0.ststate" || e.name == "saves/q0.stthumb";
        quick = quick || (e.name == "saves/quick/q2.stquick" && body == "quick");
        manual = manual || (e.name == "saves/manual/s0001.stsave" && body == "manual");
    }
    check("texts and logs redacted", text && log);
    check("a save kept, one past 8 MB left out, no exact state or thumbnail", save && !big && !state);
    check("a slot's quick and manual saves", quick && manual);
}

// ---- The update notice ------------------------------------------------------------------------------------------

void write_cache(const fs::path &data, const std::string &tag, const std::string &url, const std::string &skipped) {
    std::ofstream(data / "update.json", std::ios::binary)
        << "{\"checked_s\": 1795000000, \"tag\": \"" << tag << "\", \"url\": \"" << url << "\", \"skipped\": \""
        << skipped << "\"}\n";
}

std::string newer_now() {
    port_update_reload();
    return port_update_newer();
}

std::string status_now() {
    port_update_reload();
    return port_update_status();
}

bool says(const std::string &text, const char *part) {
    return text.find(part) != std::string::npos;
}

// Check for Updates, the test in the launcher's place (launcher/update_request.h)
void update_checks(const fs::path &data, const std::string &page) {
    const fs::path ask = data / "update-check.json", answer = data / "update-checked.json";
    std::error_code error;
    auto asked = [&] { return launcher::update_ask_take(ask); };

    set_env("ZEPTAR_UPDATE_TEST_VERSION", "");
    check("a developer's build does not check", says(port_update_check_blocked(), "release build"));
    set_env("ZEPTAR_UPDATE_TEST_VERSION", "0.1.0");
    set_env("ZEPTAR_LAUNCHER", "");
    check("nor one without the launcher", says(port_update_check_blocked(), "Requires the launcher"));
    port_update_check_start();
    check("... and asks nothing", !fs::exists(ask) && !port_update_checking());
    set_env("ZEPTAR_LAUNCHER", "1");
    set_env("ZEPTAR_UPDATE_CHECK", "0");
    check("nor with ZEPTAR_UPDATE_CHECK=0", says(port_update_check_blocked(), "turned off"));
    set_env("ZEPTAR_UPDATE_CHECK", "");

    std::ofstream(data / "update.json", std::ios::binary) << "{}";
    check("no check yet: it does not say up to date", says(status_now(), "No update check"));
    write_cache(data, "v0.2.0", page, "v0.2.0");
    check("a skipped release: it says so", says(status_now(), "v0.2.0 was skipped") && newer_now().empty());

    // the skipped release found again by a check
    check("a check can be asked for", port_update_check_blocked()[0] == 0);
    (void)launcher::update_answer_write(answer, "an earlier run's", true);
    port_update_check_start();
    const std::optional<std::string> first = asked();
    check("the launcher reads the request", first.has_value() && !fs::exists(ask));
    check("checking", port_update_checking() && says(status_now(), "Checking") &&
                          says(port_update_check_blocked(), "Checking"));
    port_update_check_start();
    check("a second press while checking asks nothing", !asked());
    set_env("ZEPTAR_UPDATE_TEST_WAIT_MS", "0"); // (the next look at once; the wait runs out, the answer is late)
    check("no answer in time", !port_update_checking() && says(status_now(), "did not answer"));
    check("the launcher's answer is written", launcher::update_answer_write(answer, *first, true));
    check("a late answer counts, the skipped release shows", !port_update_checking() && newer_now() == "v0.2.0" &&
                                                                 says(status_now(), "v0.2.0 is available"));
    set_env("ZEPTAR_UPDATE_TEST_WAIT_MS", "");
    check("not again at once", says(port_update_check_blocked(), "Available again in"));
    port_update_check_start();
    check("... and nothing is asked", !asked());

    // up to date, then a failure
    set_env("ZEPTAR_UPDATE_TEST_WAIT_MS", "0");
    write_cache(data, "v0.1.0", page, "");
    for (bool ok : {true, false}) {
        port_update_check_start();
        const std::optional<std::string> id = asked();
        check("asked again", id.has_value());
        (void)launcher::update_answer_write(answer, id.value_or(""), ok);
        (void)port_update_checking();
        check(ok ? "up to date" : "a failed check says so", says(status_now(), ok ? "up to date" : "check failed"));
    }
    set_env("ZEPTAR_UPDATE_TEST_WAIT_MS", "");
}

// The title's offer: made once a run, so the ways it is not made come first
void offer(const fs::path &data, const std::string &page) {
    auto at_title = [] {
        port_update_offer_title();
        port_update_offer_vblank();
        return port_mod_pages_first();
    };
    set_env("ZEPTAR_LAUNCHER", "1");
    fs::remove(data / "update.json");
    port_update_reload();
    check("no newer release: the title offers nothing", at_title() == 0);
    write_cache(data, "v0.2.0", page, "v0.2.0");
    port_update_reload();
    check("nor a skipped one", at_title() == 0);
    write_cache(data, "v0.2.0", page, "");
    port_update_reload();
    set_env("ZEPTAR_UPDATE_OFFERED", "v0.2.0");
    check("nor the one the launcher offered", at_title() == 0 && port_update_offer_made() == 0);
    set_env("ZEPTAR_UPDATE_OFFERED", "v0.1.5");
    port_update_offer_vblank();
    check("nothing away from the title", port_mod_pages_first() == 0);
    const int asked = at_title();
    check("a newer release is offered at the title", asked != 0 && port_update_offer_made() == 1 &&
                                                         std::string(port_mod_pages_title()) == "Zeptar v0.2.0 is available");
    check("Update, Skip This Version, Later", port_mod_pages_choice_count() == 3 &&
                                                  std::string(port_mod_pages_choice(0)) == "Update" &&
                                                  std::string(port_mod_pages_choice(1)) == "Skip This Version" &&
                                                  std::string(port_mod_pages_choice(2)) == "Later");
    check("nothing is done before the answer",
          at_title() == asked && port_update_quit_wanted() == 0 && !fs::exists(data / "update-request.json"));
    port_mod_pages_answer(asked, 0);
    check("once a run", at_title() == 0);
    const std::optional<std::string> taken = launcher::update_request_take(data / "update-request.json");
    check("its Update is the notice's: the launcher's request and the quit",
          taken && *taken == "v0.2.0" && port_update_quit_wanted() == 1);
    set_env("ZEPTAR_UPDATE_OFFERED", "");
    set_env("ZEPTAR_LAUNCHER", "");
}

void updates(const fs::path &root) {
    const fs::path data = root / "update_data";
    std::error_code error;
    fs::remove_all(data, error);
    fs::create_directories(data);
    set_env("ST_DATA_DIR", data.string());
    set_env("ZEPTAR_LAUNCHER", "");
    const std::string page = "https://github.com/verdite-project/zeptar/releases/tag/v0.2.0";

    set_env("ZEPTAR_UPDATE_TEST_VERSION", "");
    write_cache(data, "v0.2.0", page, "");
    check("a developer's build is told of nothing", port_update_version()[0] == 0 && newer_now().empty());

    set_env("ZEPTAR_UPDATE_TEST_VERSION", "0.1.0");
    check("the test's version", std::string(port_update_version()) == "0.1.0");
    fs::remove(data / "update.json", error);
    check("no update.json: no notice", newer_now().empty());
    write_cache(data, "v0.2.0", page, "");
    check("a newer release: v0.2.0", newer_now() == "v0.2.0");
    write_cache(data, "v0.1.0", page, "");
    check("the same version: no notice", newer_now().empty());
    write_cache(data, "v0.0.9", page, "");
    check("an older one: no notice", newer_now().empty());
    write_cache(data, "v0.2.0", "http://example.com/v0.2.0", "");
    check("a page that is not https: no notice", newer_now().empty());
    write_cache(data, "v0.2.0", page, "v0.2.0");
    check("skipped: no notice", newer_now().empty());
    write_cache(data, "v0.3.0", page, "v0.2.0");
    check("a later one than the skipped one is announced", newer_now() == "v0.3.0");
    std::ofstream(data / "update.json", std::ios::binary) << "not json";
    check("a broken update.json: no notice", newer_now().empty());

    write_cache(data, "v0.2.0", page, "");
    newer_now();
    port_update_skip();
    check("Skip This Version: no notice after", newer_now().empty() && port_update_newer()[0] == 0);
    std::ifstream skipped(data / "update.json");
    const std::string kept((std::istreambuf_iterator<char>(skipped)), std::istreambuf_iterator<char>());
    skipped.close(); // (Windows removes no file that is open)
    check("Skip is kept in update.json, as the launcher keeps it", kept.find("\"skipped\":\t\"v0.2.0\"") !=
                                                                         std::string::npos ||
                                                                     kept.find("\"skipped\": \"v0.2.0\"") !=
                                                                         std::string::npos);

    // Update without the launcher: the release's page (not opened in a test), no request, the game goes on
    write_cache(data, "v0.2.0", page, "");
    newer_now();
    check("not started by the launcher", port_update_by_launcher() == 0);
    port_update_start();
    check("Update without the launcher names the page and asks no update",
          std::string(port_update_message()).find(page) != std::string::npos &&
              !fs::exists(data / "update-request.json") && port_update_quit_wanted() == 0);

    offer(data, page);

    // Update under the launcher: the request the launcher takes, then the game quits
    set_env("ZEPTAR_LAUNCHER", "1");
    check("started by the launcher", port_update_by_launcher() == 1);
    port_update_start();
    check("Update under the launcher asks the game to quit", port_update_quit_wanted() == 1);
    const std::optional<std::string> taken = launcher::update_request_take(data / "update-request.json");
    check("the launcher reads the request: v0.2.0", taken && *taken == "v0.2.0");
    update_checks(data, page);
    set_env("ZEPTAR_LAUNCHER", "");
    set_env("ZEPTAR_UPDATE_TEST_VERSION", "");
    set_env("ST_DATA_DIR", "");
}

} // namespace

int main(int argc, char **argv) {
    const fs::path root = argc > 1 ? fs::path(argv[1]) : fs::temp_directory_path() / "zeptar-report-test";
    std::error_code error;
    fs::create_directories(root, error);
    set_env("ZEPTAR_REPORT_NO_OPEN", "1");
    redaction();
    links();
    logs();
    zips(root);
    bundles(root);
    updates(root);
    std::printf("%d of %d checks failed\n", failed, checked);
    return failed == 0 ? 0 : 1;
}
