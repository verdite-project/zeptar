// port/include/port/mod_pages.h: pages waiting in order, their choices, answers, and what cannot be shown
#include <port/mod_pages.h>

#include <cstdio>
#include <string>
#include <string_view>

namespace {

int failed;

void check(bool good, int line) {
    if (!good) {
        std::fprintf(stderr, "test_mod_pages.cpp:%d failed\n", line);
        failed++;
    }
}
#define CHECK(what) check(what, __LINE__)

bool answered(int page, int choice) {
    int its_page = 0, its_choice = 0;
    return port_mod_pages_take_answer(&its_page, &its_choice) == 1 && its_page == page && its_choice == choice;
}

bool none_answered() {
    int page = 0, choice = 0;
    return port_mod_pages_take_answer(&page, &choice) == 0;
}

void boxes() {
    CHECK(port_mod_pages_is_box() == 0);
    const int box = port_mod_pages_add_box("A", "a", "Yes\nNo");
    const int window = port_mod_pages_add("B", "b", "");
    CHECK(port_mod_pages_first() == box && port_mod_pages_is_box() == 1 && port_mod_pages_choice_count() == 2);
    port_mod_pages_answer(box, 1);
    CHECK(port_mod_pages_first() == window && port_mod_pages_is_box() == 0);
    port_mod_pages_clear();
}

void answer_of_one() {
    const int first = port_mod_pages_add("A", "a", "Yes\nNo");
    const int second = port_mod_pages_add("B", "b", "Yes\nNo");
    int choice = 0;
    CHECK(port_mod_pages_take_answer_of(second, &choice) == 0);
    port_mod_pages_answer(first, 0);
    port_mod_pages_answer(second, 1);
    CHECK(port_mod_pages_take_answer_of(second, &choice) == 1 && choice == 1);
    CHECK(port_mod_pages_take_answer_of(second, &choice) == 0);
    CHECK(answered(first, 0) && none_answered());
}

void in_order() {
    CHECK(port_mod_pages_first() == 0 && port_mod_pages_choice_count() == 0 && std::string_view(port_mod_pages_title()).empty());
    const int shop = port_mod_pages_add("Shop", "What will it be?", "A sword\n\nA shield\n");
    const int sign = port_mod_pages_add("Sign", "Beware", "");
    CHECK(shop > 0 && sign > shop && port_mod_pages_first() == shop);
    CHECK(port_mod_pages_choice_count() == 2 && std::string_view(port_mod_pages_choice(1)) == "A shield");
    CHECK(std::string_view(port_mod_pages_choice(2)).empty() && std::string_view(port_mod_pages_choice(-1)).empty());
    port_mod_pages_answer(sign, 0); // (not the one shown)
    CHECK(port_mod_pages_first() == shop && none_answered());
    port_mod_pages_answer(shop, 1);
    CHECK(port_mod_pages_first() == sign && port_mod_pages_choice_count() == 0);
    port_mod_pages_answer(shop, 0); // (answered already)
    port_mod_pages_answer(sign, 3);
    CHECK(answered(shop, 1) && answered(sign, PORT_MOD_PAGE_CLOSED) && none_answered());
}

void limits() {
    std::string choices;
    for (int i = 0; i < PORT_MOD_PAGE_CHOICES; i++) {
        choices += "x\n";
    }
    CHECK(port_mod_pages_add("", "", (choices + "x").c_str()) == 0);
    for (int i = 0; i < PORT_MOD_PAGES_WAITING; i++) {
        CHECK(port_mod_pages_add("", "", choices.c_str()) > 0);
    }
    CHECK(port_mod_pages_add("", "", "") == 0);
    const int first = port_mod_pages_first();
    port_mod_pages_answer(first, 0);
    port_mod_pages_clear();
    CHECK(port_mod_pages_first() == 0 && none_answered());
    CHECK(port_mod_pages_add("", "", "") > first);
    port_mod_pages_clear();
}

} // namespace

int main() {
    in_order();
    answer_of_one();
    boxes();
    limits();
    std::puts(failed == 0 ? "ok" : "failed");
    return failed == 0 ? 0 : 1;
}
