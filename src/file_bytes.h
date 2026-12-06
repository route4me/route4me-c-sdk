#ifndef R4M_FILE_BYTES_H
#define R4M_FILE_BYTES_H

#include <stddef.h>

int r4m_read_file_bytes(const char *file_name, char **data, size_t *size);

#endif
