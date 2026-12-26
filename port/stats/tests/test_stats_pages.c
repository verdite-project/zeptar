/* The pages of figures over an item screen (port/include/port/stats.h): what the Stats key and Back do to them */
#include <stdio.h>

#include <port/items.h>
#include <port/stats.h>

static int failures;
#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                     \
            failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

static void test_turning(void) {
    CHECK(port_stats_offer(PORT_FOCUS_SHOP_BUY, 2) == 0);
    CHECK(port_stats_key(0) == 1 && port_stats_offer(PORT_FOCUS_SHOP_BUY, 2) == 1);
    CHECK(port_stats_key(0) == 1 && port_stats_offer(PORT_FOCUS_SHOP_BUY, 2) == 2);
    CHECK(!port_stats_covers_figures());
    CHECK(port_stats_offer(PORT_FOCUS_SHOP_BUY, 1) == 1); /* (the next item has fewer) */
    CHECK(port_stats_key(0) == 1 && port_stats_offer(PORT_FOCUS_SHOP_BUY, 1) == 0);
}

static void test_leaving(void) {
    (void)port_stats_offer(PORT_FOCUS_SHOP_BUY, 1);
    (void)port_stats_key(0);
    CHECK(port_stats_offer(PORT_FOCUS_SHOP_CONFIRM, 1) == 0); /* another screen: the game's own page first */
    (void)port_stats_key(0);
    CHECK(port_stats_offer(PORT_FOCUS_SHOP_CONFIRM, 0) == 0); /* nothing to show: closed */
    CHECK(port_stats_key(0) == 0 && port_stats_back() == 0);
    CHECK(port_stats_offer(PORT_FOCUS_SHOP_CONFIRM, 1) == 0);
}

static void test_back(void) {
    (void)port_stats_offer(PORT_FOCUS_BOOK_ENTRY, 3);
    CHECK(port_stats_back() == 0); /* the game's */
    (void)port_stats_key(0);
    CHECK(port_stats_back() == 1 && port_stats_offer(PORT_FOCUS_BOOK_ENTRY, 3) == 0);
    /* the equip screen's pages leave its list to be used: Back is the game's there */
    (void)port_stats_offer(PORT_FOCUS_EQUIP_ITEM, 3);
    (void)port_stats_key(0);
    CHECK(port_stats_covers_figures() && port_stats_back() == 0 && port_stats_covers_figures());
}

/* the button that selects a range too: the arrange screens' */
static void test_range(void) {
    (void)port_stats_offer(PORT_FOCUS_ARRANGE, 1);
    CHECK(port_stats_key(1) == 0 && port_stats_key(0) == 1);
    (void)port_stats_offer(PORT_FOCUS_SHOP_BUY, 1);
    CHECK(port_stats_key(1) == 1);
}

int main(void) {
    test_turning();
    test_leaving();
    test_back();
    test_range();
    printf("%s\n", failures ? "stats pages test FAILED" : "stats pages test passed");
    return failures ? 1 : 0;
}
