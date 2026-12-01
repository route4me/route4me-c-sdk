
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

static void getZonePositive(void **state)
{
    (void)state;
    int ret = get_avoidance_zone("A1");
    assert_int_equal(0, ret);
}

static void getZoneNegative(void **state)
{
    (void)state;
    int ret = get_avoidance_zone("AAA");
    assert_int_equal(-9, ret);
}

static void getAllZones(void **state)
{
    (void)state;
    int ret = get_avoidance_zones();
    assert_int_equal(0, ret);
}

int main(int argc, char** argv)
{
    const struct CMUnitTest tests[] =
    {
        cmocka_unit_test(getZoneNegative),
        cmocka_unit_test(getZonePositive),
        cmocka_unit_test(getAllZones),
    };
    return cmocka_run_group_tests(tests, group_setup, group_teardown);
}

