#define main smosen_ui_main
#include "../ui/ui.c"
#undef main
#include "test.h"

static int test_ui(void)
{
    Editor e = {0};
    TEST_ASSERT_TRUE(!replace_selection(&e, "Hello world."));
    e.anchor = 6;
    e.cursor = 11;
    TEST_ASSERT_TRUE(!replace_selection(&e, "smosen"));
    TEST_ASSERT_TRUE(!strcmp(e.text, "Hello smosen.") && e.cursor == 12 &&
                     e.anchor == 12);
    e.anchor = 0;
    e.cursor = (int)strlen(e.text);
    TEST_ASSERT_TRUE(!replace_selection(&e, "one\r\ntwo\tthree"));
    TEST_ASSERT_TRUE(!strcmp(e.text, "one\ntwo three"));
    Editor before = e;
    TEST_ASSERT_TRUE(replace_selection(&e, "caf\xc3\xa9"));
    TEST_ASSERT_TRUE(!memcmp(&e, &before, sizeof e));
    e.anchor = 0;
    e.cursor = (int)strlen(e.text);
    char full[TEXT_CAP];
    memset(full, 'a', sizeof full - 1);
    full[sizeof full - 1] = 0;
    TEST_ASSERT_TRUE(!replace_selection(&e, full));
    before = e;
    TEST_ASSERT_TRUE(replace_selection(&e, "b"));
    TEST_ASSERT_TRUE(!memcmp(&e, &before, sizeof e));
    e.anchor = 0;
    e.cursor = (int)strlen(e.text);
    TEST_ASSERT_TRUE(!replace_selection(&e, ""));
    TEST_ASSERT_TRUE(!e.text[0] && e.cursor == 0 && e.anchor == 0);
    TEST_ASSERT_TRUE(!replace_selection(&e, "one two\nthree"));
    float widths[128];
    for (int i = 0; i < 128; i++)
        widths[i] = 10;
    TEST_ASSERT_TRUE(layout_text(&e, widths, 60) == 3);
    TEST_ASSERT_TRUE(e.positions[4].x == 0 && e.positions[4].y == LINE_HEIGHT);
    TEST_ASSERT_TRUE(e.positions[8].x == 0 &&
                     e.positions[8].y == LINE_HEIGHT * 2);
    TEST_ASSERT_TRUE(hit_text(&e, 0, LINE_HEIGHT) == 4);
    move_cursor(&e, TEXT_CAP * 2, false);
    TEST_ASSERT_TRUE(e.cursor == (int)strlen(e.text) && e.cursor == e.anchor);
    move_cursor(&e, -10, true);
    TEST_ASSERT_TRUE(e.cursor == 0 && e.anchor == (int)strlen(e.text));
    puts("UI editing, bounded paste, selection, wrapping and cursor checks "
         "passed");
    return 0;
}

int main(void)
{
    TEST_VERIFY(test_ui);
    printf("%d tests passed\n", tests_run);
    return tests_failed != 0;
}
