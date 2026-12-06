#include "../include/route4me.h"
#include "file_bytes.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

int r4m_read_file_bytes(const char *file_name, char **data, size_t *size)
{
    if (!file_name || !data || !size)
        return -1;
    *data = NULL;
    *size = 0;
    FILE *file = fopen(file_name, "rb");
    if (!file)
        return -1;
    /* fread fills the entire caller-owned buffer in one operation. */
    (void)setvbuf(file, NULL, _IONBF, 0);

    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return -1;
    }
    long end = ftell(file);
    if (end < 0 || (uintmax_t)end >= SIZE_MAX || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return -1;
    }
    size_t length = (size_t)end;
    char *text = malloc(length + 1);
    if (!text || fread(text, 1, length, file) != length) {
        free(text);
        fclose(file);
        return -1;
    }
    text[length] = '\0';
    fclose(file);
    *data = text;
    *size = length;
    return 0;
}

int deserialize(const char *file_name, char **data)
{
    size_t size;
    return r4m_read_file_bytes(file_name, data, &size);
}
