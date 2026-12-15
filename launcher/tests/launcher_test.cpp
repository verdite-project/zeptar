// The launcher's parts without a window (launcher/CMakeLists.txt: st_launcher_core), with a pretend game
// (fake_game.cpp, its path the first argument): the game's commands and their report lines, playing and the log, how
// the game ended, the setup's flow, and the update's checks (release_update.h, update_check.h).
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

#include "game_process.h"
#include "game_stopped.h"
#include "monocypher-ed25519.h"
#include "release_update.h"
#include "report_lines.h"
#include "setup_flow.h"
#include "sha256.h"
#include "update_check.h"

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

class Asking final : public SetupPage {
public:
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
    const auto key = release_key_from_hex(ZEPTAR_RELEASE_KEY_HEX);
    CHECK(key && *key != ReleaseKey{});
    if (!key)
        return;
    const std::string tag = "v9.9.9", name = "Zeptar-9.9.9-win-x64.zip";
    const std::string release = R"({"tag_name": "v9.9.9", "assets": [
        {"name": "Zeptar-9.9.9-win-x64.zip", "browser_download_url": "https://github.com/r/zip", "size": 1},
        {"name": "SHA256SUMS", "browser_download_url": "https://github.com/r/sums", "size": 1},
        {"name": "SHA256SUMS.sig", "browser_download_url": "https://github.com/r/sig", "size": 1}]})";
    const std::string unsigned_release = R"({"tag_name": "v9.9.9", "assets": [
        {"name": "Zeptar-9.9.9-win-x64.zip", "browser_download_url": "https://github.com/r/zip", "size": 1},
        {"name": "SHA256SUMS", "browser_download_url": "https://github.com/r/sums", "size": 1}]})";
    const ReleaseSource source{"https://api.github.com/r", "https://github.com/", *key};
    auto trusted = [&](const std::string &answer, const std::string &sums, const std::string &signature) {
        return release_trusted_asset(source, tag, name, [&](const std::string &url, std::uint64_t) {
                   return std::optional<std::string>(url.ends_with("/sums")  ? sums
                                                     : url.ends_with("/sig") ? signature
                                                                             : answer);
               })
            .trusted.has_value();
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

} // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: st_launcher_test FAKE_GAME\n");
        return 2;
    }
    const fs::path scratch = fs::temp_directory_path() / "zeptar-launcher-test";
    std::error_code error;
    fs::remove_all(scratch, error);
    fs::create_directories(scratch);
    set_env("ZEPTAR_LAUNCHER_GAME", argv[1]);
    test_report_lines();
    test_play(scratch);
    test_setup_flow();
    test_updates(scratch);
    test_release_key();
    test_commands(scratch); // (last: it points the launcher at a game that is not there)
    fs::remove_all(scratch, error);
    if (failures != 0) {
        std::fprintf(stderr, "%d checks failed\n", failures);
        return 1;
    }
    std::printf("launcher: all checks passed\n");
    return 0;
}
