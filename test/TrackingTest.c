
#include <stdarg.h>
#include <setjmp.h>
#include <stddef.h>
#include <cmocka.h>
#include <route4me.h>

static char key[] = "11111111111111111111111111111111";
const char route_id[] = "CA902292134DBC134EAF8363426BD247";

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

static void assetTrackingPositive(void **state)
{
    (void)state;
    const char id[] = "Q7G9P1L9";
    int ret = asset_tracking(id);
    assert_int_equal(0, ret);
}

static void assetTrackingNegative(void **state)
{
    (void)state;
    const char id[] = "fake";
    int ret = asset_tracking(id);
    assert_int_equal(-1, ret);
}

int main(int argc, char** argv)
{
    const struct CMUnitTest tests[] =
    {
        cmocka_unit_test(assetTrackingPositive),
        cmocka_unit_test(assetTrackingNegative),
    };
    return cmocka_run_group_tests(tests, group_setup, group_teardown);
}

