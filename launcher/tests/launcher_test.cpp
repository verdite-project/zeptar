// The launcher's parts without a window (launcher/CMakeLists.txt: st_launcher_core), with a pretend game
// (fake_game.cpp, its path the first argument): the game's commands and their report lines, playing and the log, how
// the game ended, the setup's flow, and the update's checks (release_update.h, update_check.h).
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include <array>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <thread>

#include "crash_report.h"
#include "desktop_icon.h"
#include "file_text.h"
#include "game_process.h"
#include "game_stopped.h"
#include "icon_files.h"
#include "mod_fetch.h"
#include "mod_list.h"
#include "mod_list_key.h"
#include "monocypher-ed25519.h"
#include "release_update.h"
#include "report_lines.h"
#include "setup_flow.h"
#include "sha256.h"
#include "undub.h"
#include "update_check.h"
#include "update_check_thread.h"
#include "report_bundle.hpp"
#include "zip_archive.hpp"

using namespace launcher;
namespace fs = std::filesystem;

namespace {

int failures = 0;

#define CHECK(what)                                                                                                    \
    do {                                                                                                               \
        if (!(what)) {                                                                                                 \
            std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #what);                              \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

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

std::string read_text(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void test_report_lines() {
    auto line = parse_report_line("@disc-error not it\\nreally");
    CHECK(line && line->key == "disc-error" && line->value == "not it\nreally");
    CHECK(!parse_report_line("[disc] the game's own line"));
    auto progress = parse_progress("0.5 Checking the disc");
    CHECK(progress && progress->done == 0.5f && progress->doing == "Checking the disc");
    LineSplitter lines;
    auto got = lines.feed("one\r\ntw");
    CHECK(got.size() == 1 && got[0] == "one");
    got = lines.feed("o\n");
    CHECK(got.size() == 1 && got[0] == "two");
}

void test_commands(const fs::path &scratch) {
    set_env("FAKE_GAME_FOLDER", utf8(scratch));
    set_env("FAKE_GAME_DISC", "");
    std::optional<DataStatus> status = read_data_status();
    CHECK(status && status->user_folder == utf8(scratch) && status->disc.empty() && !status->ready());

    set_env("FAKE_GAME_DISC", "D:/games/Shadow Tower (USA).cue");
    status = read_data_status();
    CHECK(status && status->disc == "D:/games/Shadow Tower (USA).cue" && status->ready());
    CHECK(status && status->log() == scratch / "zeptar.log");
    CHECK(status && status->voice_disc.empty());
    CHECK(status && status->disc_language == "en");
    CHECK(std::string(undub_words("en").choose) == "Choose Japanese disc");
    CHECK(std::string(undub_words("ja").choose) == "Choose North American disc");
    set_env("FAKE_GAME_VOICE_DISC", "D:/games/Shadow Tower (Japan).cue");
    status = read_data_status();
    CHECK(status && status->voice_disc == "D:/games/Shadow Tower (Japan).cue" && status->voice_disc_error.empty());
    set_env("FAKE_GAME_VOICE_DISC", "");
    CHECK(status && status->menu_language.empty());
    set_env("FAKE_GAME_MENU_LANGUAGE", "ja");
    status = read_data_status();
    CHECK(status && status->menu_language == "ja");
    set_env("FAKE_GAME_MENU_LANGUAGE", "");

    set_env("FAKE_GAME_DISC_ERROR", "That file cannot be opened.");
    status = read_data_status();
    CHECK(status && !status->ready() && status->disc_error == "That file cannot be opened.");
    set_env("FAKE_GAME_DISC_ERROR", "");

    const std::string good[] = {"--check-disc", "E:/discs/st.cue"};
    FinishedCommand finished = run_game_command(good);
    CHECK(finished.exit_code == 0 && finished.report.first("done") && finished.report.first("disc") == "E:/discs/st.cue");
    CHECK(finished.report.progress() && finished.report.progress()->doing == "Checking the disc");

    const std::string wrong[] = {"--check-disc", "E:/discs/wrong.cue"};
    finished = run_game_command(wrong);
    CHECK(finished.exit_code == 1 && !finished.report.first("done") && finished.report.first("error") == "not it\nreally");

    // a game that is not there: no exit code, no status
    set_env("ZEPTAR_LAUNCHER_GAME", utf8(scratch / "no-such-game"));
    CHECK(!run_game_command(good).exit_code);
    CHECK(!read_data_status());
}

void test_play(const fs::path &scratch) {
    const fs::path log = scratch / "zeptar.log";
    const std::string quit[] = {"--exit", "0", "--lines", "4"};
    CHECK(play_game(quit, log) == 0);
    const std::string first = read_text(log);
    CHECK(first.find("line 1") != std::string::npos && first.find("line 4") != std::string::npos);
    CHECK(!game_stopped(0, utf8(log)));

    const std::string offered[] = {"--offered"};
    CHECK(play_game(offered, log, "v0.2.0") == 0 && read_text(log).find("offered [v0.2.0]") != std::string::npos);
    CHECK(play_game(offered, log) == 0 && read_text(log).find("offered []") != std::string::npos);
    CHECK(play_game(quit, log) == 0);

    const std::string crash[] = {"--exit", "3", "--lines", "30"};
    const int code = play_game(crash, log);
    CHECK(code == 3);
    CHECK(read_text(scratch / "zeptar.prev.log") == first); // (the run before kept)
    const std::string second = read_text(log);
    CHECK(second.find("line 30") != std::string::npos && second.find("exit code 3") != std::string::npos);
    std::optional<GameStopped> stopped = game_stopped(code, utf8(log));
    CHECK(stopped && stopped->kind == StopKind::crash && stopped->how == "exit code 3" && stopped->log == utf8(log));

    stopped = game_stopped(1, utf8(log));
    CHECK(stopped && stopped->kind == StopKind::error);
#ifdef _WIN32
    stopped = game_stopped(int(0xC0000005u), "");
    CHECK(stopped && stopped->kind == StopKind::crash && stopped->how == "exception 0xC0000005 (access violation)");
    CHECK(!game_stopped(int(0xC000013Au), "")); // Ctrl+C
#else
    stopped = game_stopped(-11, "");
    CHECK(stopped && stopped->kind == StopKind::crash && stopped->how == "signal 11 (SIGSEGV)");
    CHECK(!game_stopped(-15, "")); // SIGTERM
    CHECK(!game_stopped(-2, ""));  // SIGINT
#endif
    CHECK(last_lines("a\nb\nc\n", 2) == "b\nc");
    CHECK(last_lines("a\nb", 5) == "a\nb");
    CHECK(last_lines("", 3).empty());
}

void write_file(const fs::path &path, const std::string &text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

// The zip's files by name (empty: it does not read)
std::map<std::string, std::string> zip_files(const fs::path &zip) {
    const std::string body = report::read_text(zip).value_or("");
    std::map<std::string, std::string> files;
    if (const auto entries = report::zip_entries({body.begin(), body.end()})) {
        for (const report::ZipEntry &entry : *entries)
            files[entry.name] = std::string(entry.data.begin(), entry.data.end());
    }
    return files;
}

void test_crash_report(const fs::path &scratch) {
    const fs::path data = scratch / "crash";
#ifdef _WIN32
    const char *home = std::getenv("USERPROFILE");
#else
    const char *home = std::getenv("HOME");
#endif
    const std::string disc = std::string(home ? home : "/home/x") + "/st.cue";
    write_file(data / "zeptar.log", "[gpu] Vulkan\n[disc] " + disc + "\n[port] crashed: signal 11\n");
    write_file(data / "zeptar.prev.log", "[port] the run before\n");
    write_file(data / "settings.ini", "settings_version = 3\ncurrent_slot = 2\n");
    write_file(data / "saves/slot01/quick/q0.stquick", "another playthrough");
    write_file(data / "saves/slot02/quick/q1.stquick", "quick");
    write_file(data / "saves/slot02/quick/q1.ststate", "exact state");
    write_file(data / "saves/slot02/saves/s0001.stsave", "manual");
    const GameStopped stopped{StopKind::crash, "signal 11 (SIGSEGV)", utf8(data / "zeptar.log")};

    const std::optional<CrashReport> made = make_crash_report(data, {stopped, "zeptar --disc " + disc, "0.2.0"});
    CHECK(made.has_value());
    if (!made)
        return;
    std::map<std::string, std::string> files = zip_files(made->zip);
    CHECK(files.count("README.txt") && files.count("system.txt") && files.count("environment.txt"));
    CHECK(files["crash.txt"].find("signal 11 (SIGSEGV)") != std::string::npos);
    CHECK(files["settings.ini"].find("current_slot = 2") != std::string::npos);
    CHECK(files["logs/previous.log"] == "[port] the run before\n");
    CHECK(files["saves/quick/q1.stquick"] == "quick" && files["saves/manual/s0001.stsave"] == "manual");
    CHECK(!files.count("saves/quick/q0.stquick") && !files.count("saves/quick/q1.ststate"));
    CHECK(home == nullptr || (files["logs/game.log"].find("~/st.cue") != std::string::npos &&
                              files["crash.txt"].find(disc) == std::string::npos));
    CHECK(made->url.find("title=The%20game%20stopped%3A%20signal%2011") != std::string::npos);
    CHECK(made->url.find("crashed%3A%20signal%2011") != std::string::npos); // (the log's end)

    // nothing kept but the log's name: still a report, from slot 1
    fs::remove(data / "settings.ini");
    fs::remove(data / "zeptar.log");
    const std::optional<CrashReport> bare = make_crash_report(data, {stopped, "zeptar", ""});
    CHECK(bare && zip_files(bare->zip).count("saves/quick/q0.stquick") == 1);
}

class Asking final : public SetupPage {
public:
    const char *name() const override { return "ASKING"; }
    bool before_game_setup() const override { return false; }
    PageAnswer draw(Window &) override { return PageAnswer::stay; }
};

void test_setup_flow() {
    std::vector<std::unique_ptr<SetupPage>> none;
    CHECK(SetupFlow(std::move(none)).finished());
    std::vector<std::unique_ptr<SetupPage>> two;
    two.push_back(std::make_unique<Asking>());
    two.push_back(std::make_unique<Asking>());
    SetupFlow flow(std::move(two));
    flow.answer(PageAnswer::stay);
    CHECK(flow.page_number() == 0 && !flow.finished());
    flow.answer(PageAnswer::next);
    flow.answer(PageAnswer::next);
    CHECK(flow.finished() && flow.page_count() == 2);
}

void test_updates(const fs::path &scratch) {
    CHECK(release_tag_is_plain("v0.2.0") && release_tag_is_plain("1.0.0-rc1"));
    CHECK(!release_tag_is_plain("../x") && !release_tag_is_plain("v") && !release_tag_is_plain("v1/2"));
    CHECK(version_is_newer("v0.2.0", "0.1.9") && !version_is_newer("v0.1.0", "0.1.0") && !version_is_newer("x", "0.1"));

    const std::string answer = R"({"tag_name": "v0.2.0", "assets": [
        {"name": "Zeptar-0.2.0-win-x64.zip", "browser_download_url": "https://github.com/a/zip", "size": 10},
        {"name": "Zeptar-0.2.0-win-x64-setup.exe", "browser_download_url": "https://github.com/a/exe", "size": 11},
        {"name": "Zeptar-0.2.0-x86_64.AppImage", "browser_download_url": "https://evil.example/a", "size": 12}]})";
    auto zip = release_asset(answer, "v0.2.0", "-win-x64.zip", "https://github.com/");
    CHECK(zip && zip->name == "Zeptar-0.2.0-win-x64.zip" && zip->size_bytes == 10);
    CHECK(!release_asset(answer, "v0.2.0", "-x86_64.AppImage", "https://github.com/")); // (not on GitHub)
    CHECK(!release_asset(answer, "v0.3.0", "-win-x64.zip", "https://github.com/"));     // (another release)

    const std::string digest = sha256_hex(std::span<const std::uint8_t>());
    CHECK(digest == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    const std::string sums = digest + "  Zeptar-0.2.0-win-x64.zip\n";
    CHECK(release_sums_digest(sums, "Zeptar-0.2.0-win-x64.zip") == digest);
    CHECK(!release_sums_digest(sums, "other"));

    std::uint8_t seed[32] = {1, 2, 3}, secret[64], public_key[32], signature[64];
    crypto_ed25519_key_pair(secret, public_key, seed);
    crypto_ed25519_sign(signature, secret, reinterpret_cast<const std::uint8_t *>(sums.data()), sums.size());
    std::string signature_hex;
    for (std::uint8_t b : signature) {
        char hex[3];
        std::snprintf(hex, sizeof hex, "%02x", b);
        signature_hex += hex;
    }
    ReleaseKey key{};
    std::memcpy(key.data(), public_key, 32);
    CHECK(release_signed_by(key, sums, signature_hex + "\n"));
    CHECK(!release_signed_by(key, sums + " ", signature_hex));
    CHECK(!release_signed_by(ReleaseKey{}, sums, signature_hex)); // (the all-zero key of a build without one)
    // ... even with the all-zero signature, which Ed25519's check alone lets through for some texts
    const std::string zero_signature(128, '0');
    const std::array<std::uint8_t, 32> zero_key{};
    const std::array<std::uint8_t, 64> zero_bytes{};
    int passing = 0;
    for (int n = 0; n < 32; n++) {
        const std::string text = "pretend SHA256SUMS " + std::to_string(n);
        if (crypto_ed25519_check(zero_bytes.data(), zero_key.data(), reinterpret_cast<const std::uint8_t *>(text.data()),
                                 text.size()) == 0)
            passing++;
        CHECK(!release_signed_by(ReleaseKey{}, text, zero_signature));
    }
    std::printf("launcher: %d of 32 texts pass Ed25519's own check with the all-zero key and signature\n", passing);

    const fs::path request = scratch / "update-request.json";
    CHECK(update_request_write(request, "v0.2.0"));
    CHECK(update_request_take(request) == "v0.2.0");
    CHECK(!fs::exists(request) && !update_request_take(request));

    // the kept answer: newer once, never after Skip
    const fs::path state = scratch / "update.json";
    UpdateCheckRequest check;
    check.running_version = "0.1.0";
    check.state_file = state;
    check.now_s = 1000000;
    check.pace = UpdatePace::Now;
    check.fetch_latest = [] {
        return std::optional<std::string>(R"({"tag_name": "v0.2.0", "html_url": "https://github.com/x/y"})");
    };
    auto newer = update_check_run(check);
    CHECK(newer && newer->tag == "v0.2.0");
    check.pace = UpdatePace::Hourly;
    check.fetch_latest = [] { return std::optional<std::string>(); };
    CHECK(update_check_run(check)); // (from update.json)
    update_check_skip(state, "v0.2.0");
    CHECK(!update_check_run(check));
}

// The check beside the game (update_check_thread.h), with a file in GitHub's place: once at the start, then when the
// game asks; a file that is not there, or that names no release, is a failed check
void test_update_thread(const fs::path &scratch) {
    const fs::path folder = scratch / "update thread", latest = folder / "latest.json";
    const fs::path ask = folder / "update-check.json", answer = folder / "update-checked.json";
    fs::create_directories(folder);
    auto publish = [&](const char *text) { std::ofstream(latest, std::ios::binary) << text; };
    auto answered = [&](const char *id) -> std::optional<bool> {
        CHECK(update_ask_write(ask, id));
        for (int i = 0; i < 400; i++) { // (20 s at most)
            if (const std::optional<bool> ok = update_answer_read(answer, id))
                return ok;
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        return std::nullopt;
    };
    std::string url = latest.generic_string();
    for (std::size_t at = 0; (at = url.find(' ', at)) != std::string::npos;)
        url.replace(at, 1, "%20");
    set_env("ZEPTAR_UPDATE_LATEST_URL", (url.front() == '/' ? "file://" : "file:///") + url);
    publish(R"({"tag_name": "v0.2.0", "html_url": "https://github.com/x/y"})");
    CHECK(update_ask_write(ask, "left from an earlier run"));
    {
        const UpdateCheckThread thread(folder / "update.json", "0.1.0");
        CHECK(answered("one") == true);
        CHECK(update_check_kept(folder / "update.json").tag == "v0.2.0");
        publish(R"({"tag_name": "v0.3.0", "html_url": "https://github.com/x/y"})");
        CHECK(answered("two") == true);
        CHECK(update_check_kept(folder / "update.json").tag == "v0.3.0");
        CHECK(!update_answer_read(answer, "one")); // (an earlier request's answer is not this one's)
        publish(R"({"message": "API rate limit exceeded"})");
        CHECK(answered("three") == false);
        std::error_code error;
        fs::remove(latest, error);
        CHECK(answered("four") == false);
        CHECK(update_check_kept(folder / "update.json").tag == "v0.3.0"); // (what was known stands)
    }
    {
        const UpdateCheckThread developer(folder / "update.json", "");
        CHECK(update_ask_write(ask, "five"));
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        CHECK(!update_answer_read(answer, "five")); // (a developer's build: no thread)
    }
    set_env("ZEPTAR_UPDATE_LATEST_URL", "");
}

// The release key this build carries (deploy/release-key.pub, compiled in as the launcher's is): a release whose
// SHA256SUMS is unsigned, signed by another key or changed after signing is refused. Taking a release really signed
// with it needs the private key, which only the owner has: ZEPTAR_RELEASE_KEY_CHECK=FILE, a SHA256SUMS that lists
// Zeptar-9.9.9-win-x64.zip and is signed with `scripts/release-sign.sh sign FILE` (FILE.sig beside it), checks that.
void test_release_key() {
#ifndef ZEPTAR_RELEASE_KEY_HEX
#define ZEPTAR_RELEASE_KEY_HEX ""
#endif
    if (ZEPTAR_RELEASE_KEY_HEX[0] == 0) {
        std::printf("launcher: no deploy/release-key.pub in this build: release key checks skipped\n");
        return;
    }
    const std::vector<ReleaseKey> keys = release_keys_from_hex(ZEPTAR_RELEASE_KEY_HEX);
    CHECK(!keys.empty() && std::find(keys.begin(), keys.end(), ReleaseKey{}) == keys.end());
    CHECK(release_keys_from_hex("").empty() && release_keys_from_hex(ZEPTAR_RELEASE_KEY_HEX ",12").empty());
    const std::string tag = "v9.9.9", name = "Zeptar-9.9.9-win-x64.zip";
    const std::string release = R"({"tag_name": "v9.9.9", "assets": [
        {"name": "Zeptar-9.9.9-win-x64.zip", "browser_download_url": "https://github.com/r/zip", "size": 1},
        {"name": "SHA256SUMS", "browser_download_url": "https://github.com/r/sums", "size": 1},
        {"name": "SHA256SUMS.sig", "browser_download_url": "https://github.com/r/sig", "size": 1}]})";
    const std::string unsigned_release = R"({"tag_name": "v9.9.9", "assets": [
        {"name": "Zeptar-9.9.9-win-x64.zip", "browser_download_url": "https://github.com/r/zip", "size": 1},
        {"name": "SHA256SUMS", "browser_download_url": "https://github.com/r/sums", "size": 1}]})";
    const ReleaseSource source{"https://api.github.com/r", "https://github.com/", keys};
    auto trusted_from = [&](const ReleaseSource &from, const std::string &answer, const std::string &sums,
                            const std::string &signature) {
        return release_trusted_asset(from, tag, name, [&](const std::string &url, std::uint64_t) {
                   return std::optional<std::string>(url.ends_with("/sums")  ? sums
                                                     : url.ends_with("/sig") ? signature
                                                                             : answer);
               })
            .trusted.has_value();
    };
    auto trusted = [&](const std::string &answer, const std::string &sums, const std::string &signature) {
        return trusted_from(source, answer, sums, signature);
    };
    const std::string sums = std::string(64, 'a') + "  " + name + "\n";
    std::uint8_t seed[32] = {9, 9, 9}, secret[64], other_public[32], signature[64];
    crypto_ed25519_key_pair(secret, other_public, seed);
    crypto_ed25519_sign(signature, secret, reinterpret_cast<const std::uint8_t *>(sums.data()), sums.size());
    std::string other_hex;
    for (std::uint8_t b : signature) {
        char hex[3];
        std::snprintf(hex, sizeof hex, "%02x", b);
        other_hex += hex;
    }
    CHECK(!trusted(unsigned_release, sums, ""));          // (no SHA256SUMS.sig)
    CHECK(!trusted(release, sums, ""));                   // (an empty one)
    CHECK(!trusted(release, sums, std::string(128, '0'))); // (all zeros)
    CHECK(!trusted(release, sums, other_hex));            // (another key's)
    ReleaseSource with_other = source; // (the last of several keys is as good as the first)
    with_other.keys.emplace_back();
    std::copy(std::begin(other_public), std::end(other_public), with_other.keys.back().begin());
    CHECK(trusted_from(with_other, release, sums, other_hex));
    CHECK(!trusted_from(with_other, release, sums + "x", other_hex));
    CHECK(!trusted_from({source.release_url, source.url_prefix, {}}, release, sums, other_hex)); // (no keys)

    const char *check_file = std::getenv("ZEPTAR_RELEASE_KEY_CHECK");
    if (check_file == nullptr || check_file[0] == 0) {
        std::printf("launcher: release key %.16s...: unsigned and wrongly signed releases refused "
                    "(no ZEPTAR_RELEASE_KEY_CHECK: a good signature not tried)\n",
                    ZEPTAR_RELEASE_KEY_HEX);
        return;
    }
    const std::string good_sums = read_text(check_file);
    const std::string good_signature = read_text(std::string(check_file) + ".sig");
    CHECK(good_sums.find(name) != std::string::npos && !good_signature.empty());
    CHECK(trusted(release, good_sums, good_signature));
    const std::string changed = good_sums + std::string(64, 'b') + "  other\n";
    CHECK(!trusted(release, changed, good_signature)); // (changed after signing)
    CHECK(!trusted(unsigned_release, good_sums, good_signature));
    std::printf("launcher: release key %.16s...: a good signature taken; unsigned, wrongly signed and changed "
                "releases refused\n",
                ZEPTAR_RELEASE_KEY_HEX);
}

// ---- Mods from verdite.org (mod_list.h, mod_fetch.h) ----

std::string hex_of(const std::uint8_t *bytes, std::size_t count) {
    std::string out;
    for (std::size_t i = 0; i < count; ++i) {
        char digits[3];
        std::snprintf(digits, sizeof(digits), "%02x", bytes[i]);
        out += digits;
    }
    return out;
}

// The site's key, made for the test, and its signatures as the site writes them
struct TestSigner {
    std::uint8_t secret[64];
    ReleaseKey key{};
    TestSigner() {
        std::uint8_t seed[32] = {7};
        crypto_ed25519_key_pair(secret, key.data(), seed);
    }
    [[nodiscard]] std::string sign(const std::string &text) const {
        std::uint8_t signature[64];
        crypto_ed25519_sign(signature, secret, reinterpret_cast<const std::uint8_t *>(text.data()), text.size());
        return hex_of(signature, sizeof(signature)) + "\n";
    }
};

void write_text(const fs::path &file, const std::string &text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

struct EntryParts {
    std::string id = "hello";
    std::string game = "zeptar";
    std::string folder = "Hello.Mod";
    std::string url = "https://github.com/someone/mods/hello.stmod";
    std::string sha256 = std::string(64, 'a');
    std::string size = "12";
    std::string code = "\"has_code\": false,";
};
std::string entry_text(const EntryParts &p) {
    return "{\"id\": \"" + p.id + "\", \"game\": \"" + p.game + "\", \"name\": \"Hello\", \"author\": \"Someone\", " + p.code +
           " \"version\": \"1.0\", \"requires\": [\"other\"], \"download\": {\"url\": \"" + p.url + "\", \"size_bytes\": " +
           p.size + ", \"sha256\": \"" + p.sha256 + "\", \"folder\": \"" + p.folder + "\"}}\n";
}

void test_mod_links() {
    CHECK(is_mod_link("zeptar://install/hello") && is_mod_link("zeptar:nonsense") && !is_mod_link("disc.cue"));
    CHECK(mod_link_id("zeptar://install/hello-2") == "hello-2");
    CHECK(mod_link_id("zeptar://install/hello/") == "hello");
    for (const char *bad : {"zeptar://install/", "zeptar://install/a", "zeptar://install/-ab", "zeptar://install/Hello",
                            "zeptar://install/../etc", "zeptar://install/a/b", "zeptar://install/ab?x=1",
                            "zeptar://install/ab%2f", "holyland://install/hello", "zeptar://remove/hello"})
        CHECK(!mod_link_id(bad));
    CHECK(!mod_link_id("zeptar://install/" + std::string(41, 'a')) && mod_link_id("zeptar://install/" + std::string(40, 'a')));
    CHECK(release_key_from_hex(mod_list_key_hex).has_value());
}

void test_mod_entries() {
    const TestSigner signer;
    const ModListSource source{"https://site/", "https://github.com/", signer.key, Protocols::https_only};
    const auto taken = [&](const EntryParts &parts) {
        const std::string text = entry_text(parts);
        return listed_mod(source, "hello", text, signer.sign(text));
    };
    const ListedModOrWhy good = taken({});
    CHECK(good.mod && good.mod->name == "Hello" && good.mod->folder == "Hello.Mod" && good.mod->size_bytes == 12);
    CHECK(good.mod && !good.mod->has_code && good.mod->needs == std::vector<std::string>{"other"});
    const ListedModOrWhy unsaid = taken({.code = ""});
    CHECK(unsaid.mod && unsaid.mod->has_code); // (not said: taken as having code)

    CHECK(!taken({.id = "other"}).mod);
    CHECK(!taken({.game = "holyland"}).mod);
    CHECK(!taken({.url = "http://github.com/x"}).mod && !taken({.url = "https://github.com.evil/x"}).mod);
    CHECK(!taken({.sha256 = "abc"}).mod);
    for (const char *folder : {"", "../x", "a/b", "a\\\\b", ".hidden", "_off", "dot.", "c:x"})
        CHECK(!taken({.folder = folder}).mod);
    for (const char *size : {"0", "-1", "1e12", "\"12\"", "null"})
        CHECK(!taken({.size = size}).mod);

    const std::string text = entry_text({});
    CHECK(!listed_mod(source, "hello", text, "").mod);
    CHECK(!listed_mod(source, "hello", text, std::string(128, '0')).mod);
    CHECK(!listed_mod(source, "hello", text + " ", signer.sign(text)).mod); // (changed after signing)
    ModListSource no_key = source;
    no_key.key = {};
    CHECK(!listed_mod(no_key, "hello", text, std::string(128, '0')).mod);
    for (const char *broken : {"", "[]", "{", "null", "{\"download\": 3}"})
        CHECK(!listed_mod(source, "hello", broken, signer.sign(broken)).mod);
}

ModFetch::View wait_while(const ModFetch &fetch, ModFetch::State state) {
    for (int i = 0; i < 200 && fetch.view().state == state; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    return fetch.view();
}

// A site that takes the connection and never answers
class SilentSite {
public:
    SilentSite() {
#ifdef _WIN32
        WSADATA data;
        CHECK(WSAStartup(MAKEWORD(2, 2), &data) == 0);
#endif
        socket_ = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t size = sizeof address;
        CHECK(bind(socket_, reinterpret_cast<sockaddr *>(&address), size) == 0);
        CHECK(listen(socket_, 4) == 0);
        CHECK(getsockname(socket_, reinterpret_cast<sockaddr *>(&address), &size) == 0);
        port_ = ntohs(address.sin_port);
    }
    SilentSite(const SilentSite &) = delete;
    SilentSite &operator=(const SilentSite &) = delete;
    ~SilentSite() {
#ifdef _WIN32
        closesocket(socket_);
        WSACleanup();
#else
        close(socket_);
#endif
    }
    [[nodiscard]] std::string address() const { return "https://127.0.0.1:" + std::to_string(port_) + "/"; }

private:
#ifdef _WIN32
    SOCKET socket_;
#else
    int socket_;
#endif
    int port_ = 0;
};

// The window closed while the mod is looked up: the launcher ends at once, whatever the site does
void test_mod_fetch_closed(const fs::path &scratch) {
    const fs::path mods = scratch / "mods-closed";
    fs::create_directories(mods);
    const SilentSite site;
    ModListSource source;
    source.site = site.address();
    source.protocols = Protocols::https_only;
    std::chrono::steady_clock::time_point closed;
    {
        const ModFetch fetch(source, "hello", mods);
        std::this_thread::sleep_for(std::chrono::seconds(1));
        CHECK(fetch.view().state == ModFetch::State::looking);
        closed = std::chrono::steady_clock::now();
    }
    CHECK(std::chrono::steady_clock::now() - closed < std::chrono::seconds(3));
    CHECK(fs::is_empty(mods));
}

// A pretend site in a folder, by file:// (as ZEPTAR_MODS_URL gives one)
void test_mod_fetch(const fs::path &scratch) {
    const TestSigner signer;
    const fs::path site = scratch / "site";
    const fs::path mods = scratch / "mods";
    fs::create_directories(mods);
    const auto address = [](const fs::path &path) {
        const std::string text = path.generic_string();
        return (text.starts_with('/') ? "file://" : "file:///") + text;
    };
    const std::string package = "not a zip: the game says so, not the launcher";
    write_text(site / "hello.stmod", package);
    EntryParts parts;
    parts.url = address(site / "hello.stmod");
    parts.sha256 = file_sha256(site / "hello.stmod").value_or("");
    parts.size = std::to_string(package.size());
    const auto publish = [&](const EntryParts &entry) {
        write_text(site / "hello/entry.json", entry_text(entry));
        write_text(site / "hello/entry.json.sig", signer.sign(entry_text(entry)));
    };
    publish(parts);
    set_env("ZEPTAR_MODS_URL", address(site));
    set_env("ZEPTAR_MODS_KEY", hex_of(signer.key.data(), signer.key.size()));
    const ModListSource source = mod_list_source();
    {
        ModFetch fetch(source, "hello", mods);
        CHECK(wait_while(fetch, ModFetch::State::looking).state == ModFetch::State::asking);
        CHECK(fs::is_empty(mods)); // (nothing kept before the player agrees)
        fetch.accept();
        CHECK(wait_while(fetch, ModFetch::State::downloading).state == ModFetch::State::waiting);
        CHECK(read_text(mods / "Hello.Mod.stmod") == package);
    }
    fs::remove(mods / "Hello.Mod.stmod");
    write_text(site / "hello.stmod", std::string(package.size(), 'x')); // (as large, another file)
    {
        ModFetch fetch(source, "hello", mods);
        CHECK(wait_while(fetch, ModFetch::State::looking).state == ModFetch::State::asking);
        fetch.accept();
        CHECK(wait_while(fetch, ModFetch::State::downloading).state == ModFetch::State::failed);
    }
    CHECK(!fetch_listed_mod(source, "nothing", mods, nullptr).mod);
    fs::remove(site / "hello/entry.json.sig");
    CHECK(!fetch_listed_mod(source, "hello", mods, nullptr).mod);
    CHECK(fs::is_empty(mods));
    set_env("ZEPTAR_MODS_URL", "");
    set_env("ZEPTAR_MODS_KEY", "");
    CHECK(mod_list_source().site == "https://verdite.org/mods/zeptar/");
}

// A made-up save picture: red at the top left, see-through but for that
PortCardIcon made_up_icon() {
    PortCardIcon icon{};
    icon.rgba[0] = 255;
    icon.rgba[3] = 255;
    return icon;
}

std::uint32_t little32(const std::string &bytes, std::size_t at) {
    std::uint32_t value = 0;
    for (std::size_t i = 4; i-- > 0;)
        value = value << 8 | static_cast<unsigned char>(bytes.at(at + i));
    return value;
}

void test_icon_files() {
    const std::string png = icon_png(made_up_icon(), 2);
    CHECK(png.starts_with("\x89PNG\r\n\x1a\n") && png.substr(12, 4) == "IHDR" && png.at(19) == 32 && png.at(23) == 32);
    // (the last chunk's name and CRC, known for every PNG)
    CHECK(png.ends_with(std::string("IEND\xae\x42\x60\x82")));
    CHECK(icon_png(made_up_icon(), 16).size() > 256 * 256 * 4); // (several stored blocks)

    const std::string ico = icon_ico(made_up_icon());
    CHECK(ico.substr(0, 6) == std::string("\0\0\1\0\6\0", 6));
    std::size_t end = 6 + 6 * 16;
    for (std::size_t i = 0; i < 6; ++i) { // the pictures one after another, to the file's end
        const std::size_t entry = 6 + i * 16;
        CHECK(little32(ico, entry + 12) == end);
        end += little32(ico, entry + 8);
    }
    CHECK(end == ico.size());
    CHECK(static_cast<unsigned char>(ico.at(6 + 5 * 16)) == 0); // (256)
    const std::size_t first = little32(ico, 6 + 12);
    CHECK(little32(ico, first + 4) == 16 && little32(ico, first + 8) == 32);
    CHECK(ico.substr(first + 40 + 15 * 16 * 4, 4) == std::string("\0\0\xff\xff", 4)); // the top row is the last
}

#ifndef _WIN32
// The icon theme and the menu entry, in a data folder of the test's own
void test_desktop_icon(const fs::path &scratch) {
    const fs::path data = scratch / "desktop";
    const fs::path entry = data / "applications/zeptar.desktop";
    const fs::path png = data / "icons/hicolor/48x48/apps/zeptar.png";
    set_env("XDG_DATA_HOME", data.string());
    set_env("XDG_DATA_DIRS", (scratch / "system").string());
    set_env("APPIMAGE", "");
    put_icon_on_desktop(made_up_icon(), scratch);
    CHECK(!fs::exists(data)); // (not an AppImage: nothing)

    set_env("APPIMAGE", "/games/My Zeptar.AppImage");
    set_env("ZEPTAR_ICON_INSTALL", "0");
    put_icon_on_desktop(made_up_icon(), scratch);
    CHECK(!fs::exists(data));

    set_env("ZEPTAR_ICON_INSTALL", "");
    put_icon_on_desktop(made_up_icon(), scratch);
    CHECK(read_whole(png) == icon_png(made_up_icon(), 3));
    CHECK(read_whole(entry).find("Exec=\"/games/My Zeptar.AppImage\"\n") != std::string::npos);
    const fs::file_time_type written = fs::last_write_time(png);
    set_env("APPIMAGE", "/games/Zeptar.AppImage"); // (moved: our entry follows)
    put_icon_on_desktop(made_up_icon(), scratch);
    CHECK(read_whole(entry).find("Exec=/games/Zeptar.AppImage\n") != std::string::npos);
    CHECK(fs::last_write_time(png) == written);

    write_text(entry, "[Desktop Entry]\nName=The player's own\n");
    put_icon_on_desktop(made_up_icon(), scratch);
    CHECK(read_whole(entry) == "[Desktop Entry]\nName=The player's own\n");
    fs::remove(entry);
    write_text(scratch / "system/applications/zeptar.desktop", "[Desktop Entry]\n");
    put_icon_on_desktop(made_up_icon(), scratch);
    CHECK(!fs::exists(entry)); // (a package's is enough)
    for (const char *name : {"XDG_DATA_HOME", "XDG_DATA_DIRS", "APPIMAGE", "ZEPTAR_ICON_INSTALL"})
        set_env(name, "");
}
#endif

} // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: st_launcher_test FAKE_GAME\n");
        return 2;
    }
    // (a folder a build: two builds' tests may run at once)
    const std::string build = std::to_string(std::hash<std::string>{}(argv[1]));
    const fs::path scratch = fs::temp_directory_path() / ("zeptar-launcher-test-" + build);
    std::error_code error;
    fs::remove_all(scratch, error);
    fs::create_directories(scratch);
    set_env("ZEPTAR_LAUNCHER_GAME", argv[1]);
    test_report_lines();
    test_play(scratch);
    test_crash_report(scratch);
    test_setup_flow();
    test_updates(scratch);
    test_update_thread(scratch);
    test_release_key();
    test_mod_links();
    test_mod_entries();
    test_mod_fetch(scratch);
    test_mod_fetch_closed(scratch);
    test_icon_files();
#ifndef _WIN32
    test_desktop_icon(scratch);
#endif
    test_commands(scratch); // (last: it points the launcher at a game that is not there)
    fs::remove_all(scratch, error);
    if (failures != 0) {
        std::fprintf(stderr, "%d checks failed\n", failures);
        return 1;
    }
    std::printf("launcher: all checks passed\n");
    return 0;
}
