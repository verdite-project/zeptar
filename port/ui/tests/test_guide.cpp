// The Guide's topics (port/ui/guide.h): every topic well formed (its summary first, its tables even, its names and
// keys known, no colon-then-list), short Title Case titles, unique ids, and the page's RML with nothing left of the
// markup
#include <cstdio>
#include <cstring>
#include <set>
#include <string>

#include "guide.h"
#include <port/ui_text.h>

static int failures;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static std::string key_picture(int action) {
    return "<kc>" + std::to_string(action) + "</kc>";
}

int main() {
    std::string problems = guide_check();
    if (!problems.empty()) {
        std::printf("%s", problems.c_str());
    }
    CHECK(problems.empty());
    CHECK(guide_topic_count() >= 8);
    std::set<std::string> ids;
    for (int t = 0; t < guide_topic_count(); t++) {
        const char *title = guide_topic_title(t);
        CHECK(std::strlen(title) > 0 && std::strlen(title) <= 14); // (the topic list's narrow column)
        CHECK(title[0] >= 'A' && title[0] <= 'Z');
        // (Title Case: each word capitalised but the small ones)
        for (const char *p = title; *p != 0; p++) {
            if (p != title && p[-1] == ' ' && std::strncmp(p, "and ", 4) != 0 && std::strncmp(p, "of ", 3) != 0) {
                CHECK(*p >= 'A' && *p <= 'Z');
            }
        }
        CHECK(ids.insert(guide_topic_id(t)).second);
        CHECK(guide_topic_of(guide_topic_id(t)) == t);
        std::string rml = guide_topic_rml(t, key_picture);
        CHECK(rml.find("<gtitle>") == 0);
        CHECK(rml.find("<gsum>") != std::string::npos);
        CHECK(rml.find('{') == std::string::npos && rml.find('*') == std::string::npos);
        for (const GuideBlock &b : guide_blocks(t)) {
            if (b.kind != GuideBlockKind::table) {
                std::string plain = guide_plain(b.text, nullptr);
                CHECK(plain.find('*') == std::string::npos && plain.find("{K:") == std::string::npos);
            }
        }
    }
    CHECK(guide_topic_of("none") == -1);
    // the names: the fallbacks until the disc's are given, the elements in the reading text's case
    std::string attributes = guide_topic_rml(guide_topic_of("attributes"), key_picture);
    CHECK(attributes.find("STR") != std::string::npos && attributes.find("Fire and Cold") != std::string::npos);
    guide_set_names(GuideNames{[](int) { return "XX"; }, [](int) { return "FIRE"; }, [](int) { return "SLASH"; }});
    attributes = guide_topic_rml(guide_topic_of("attributes"), key_picture);
    CHECK(attributes.find("XX") != std::string::npos && attributes.find("Fire and Fire") != std::string::npos);
    // a key as its picture, and as plain text its binding's name
    std::string panels = guide_topic_rml(guide_topic_of("panels"), key_picture);
    CHECK(panels.find("<kc>") != std::string::npos);
    CHECK(guide_plain("Press {K:stats}.", [](int) { return "F6"; }) == "Press [F6].");
    CHECK(guide_plain("*x2* now", nullptr) == "x2 now");
    // the Japanese page, as well formed (its words: port/text/tests/)
    CHECK(port_menu_language_set("ja") == 0);
    problems = guide_check();
    std::printf("%s", problems.c_str());
    CHECK(problems.empty());
    std::string japanese = guide_topic_rml(guide_topic_of("attributes"), key_picture);
    CHECK(japanese.find("<gtitle>能力値</gtitle>") == 0 && japanese.find("XX") != std::string::npos);
    CHECK(guide_blocks(guide_topic_of("attributes"))[0].text.find("Each point") == 0); // (the developers' menu's)
    std::printf("%s\n", failures ? "guide test FAILED" : "guide test passed");
    return failures ? 1 : 0;
}
