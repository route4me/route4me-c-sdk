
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

static void getAllStreets(void **state)
{
    (void)state;
    struct Limit limit = {10,6};
    int ret = get_all_streets(&limit);
    assert_int_equal(0, ret);
}

static void getOneStreet(void **state)
{
    (void)state;
    int seqno = 1;
    int ret = get_street_address(seqno);
    assert_int_equal(0, ret);
}

int main(int argc, char** argv)
{
    const struct CMUnitTest tests[] =
    {
        cmocka_unit_test(getAllStreets),
        cmocka_unit_test(getOneStreet),
    };
    return cmocka_run_group_tests(tests, group_setup, group_teardown);
}

