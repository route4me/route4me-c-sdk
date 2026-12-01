
#include <stdarg.h>
#include <setjmp.h>
#include <stddef.h>
#include <cmocka.h>
#include <route4me.h>

static char key[] = "11111111111111111111111111111111";

static int group_setup(void **state)
{
    (void)state;
    init(key, 1);
    return 0;
}

static int group_teardown(void **state)
{
    (void)state;
    cleanUp();
    return 0;
}

static void getAllOrders(void **state)
{
    (void)state;
    int ret = get_all_orders();
    assert_int_equal(0, ret);
}

static void getCustomOrders(void **state)
{
    (void)state;
    struct Limit limit = {0,100};
    int ret = get_custom_orders("order_id,member_id", &limit);
    assert_int_equal(0, ret);
}

int main(int argc, char** argv)
{
    const struct CMUnitTest tests[] =
    {
        cmocka_unit_test(getAllOrders),
        cmocka_unit_test(getCustomOrders),
    };
    return cmocka_run_group_tests(tests, group_setup, group_teardown);
}

