#include <route4me.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(void)
{
    char *key = getenv("ROUTE4ME_API_KEY");
    if (!key || !*key || strlen(key) >= 100) {
        fputs("Set ROUTE4ME_API_KEY to a nonempty key shorter than 100 bytes.\n", stderr);
        return EXIT_FAILURE;
    }
    json_object *purchase = json_object_from_fd(0);
    if (!purchase) {
        fputs("Supply the JSON purchase object on standard input.\n", stderr);
        return EXIT_FAILURE;
    }
    init(key, 0);
    int result = purchase_user_license(purchase);
    if (result)
        fprintf(stderr, "User license request failed (SDK error %d).\n", result);
    else
        puts("Received the user license service reply.");
    cleanUp();
    json_object_put(purchase);
    return result ? EXIT_FAILURE : EXIT_SUCCESS;
}
