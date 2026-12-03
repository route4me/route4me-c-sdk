#include <route4me.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char **argv)
{
    char *data = NULL;
    if (argc != 2 || deserialize(argv[1], &data))
        return 1;
    int mismatch = strcmp(data, "{\"id\":1}\n");
    free(data);
    return mismatch != 0;
}
