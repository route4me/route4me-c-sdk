#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result = ERR_PARAM;
    if (argc == 2 && !strcmp(argv[1], "list"))
        result = list_optimization_profiles_v5();
    else if (argc == 3 && !strcmp(argv[1], "get"))
        result = get_optimization_profile_v5(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "create"))
        result = create_optimization_profile_v5(argv[2]);
    else if (argc == 4 && !strcmp(argv[1], "update"))
        result = update_optimization_profile_v5(argv[2], argv[3]);
    else if (argc == 3 && !strcmp(argv[1], "delete"))
        result = delete_optimization_profile_v5(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "save-entities"))
        result = save_optimization_profile_entities_v5(argv[2]);
    else if (argc == 3 && !strcmp(argv[1], "delete-entities"))
        result = delete_optimization_profile_entities_v5(argv[2]);
    else if (argc == 4 && !strcmp(argv[1], "assign"))
        result = assign_optimization_profile_to_order_group_v5(argv[2], argv[3]);

    if (result == ERR_PARAM)
        fputs("Usage: OptimizationProfiles list | get PROFILE_ID | create PROFILE_JSON\n"
              "       OptimizationProfiles update PROFILE_ID PROFILE_JSON | delete PROFILE_ID\n"
              "       OptimizationProfiles save-entities ITEMS_JSON | delete-entities ITEMS_JSON\n"
              "       OptimizationProfiles assign GROUP_ID PROFILE_ID\n", stderr);
    else if (result)
        fprintf(stderr, "Profile request failed (SDK error %d).\n", result);
    else if (getRawResponse())
        puts(getRawResponse());
    cleanUp();
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
