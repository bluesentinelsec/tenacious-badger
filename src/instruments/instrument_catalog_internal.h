/* The files of resources/instruments, built into the library by cmake/EmbedFiles.cmake. */
#ifndef TB_INSTRUMENT_CATALOG_INTERNAL_H
#define TB_INSTRUMENT_CATALOG_INTERNAL_H

#include <stddef.h>

typedef struct tb_instrument_catalog_file
{
    const char *path; /* From that directory: `guitars/jazz-guitar.json`. */
    const unsigned char *bytes;
    size_t length;
} tb_instrument_catalog_file;

extern const tb_instrument_catalog_file tb_instrument_catalog_files[];
extern const size_t tb_instrument_catalog_file_count;

#endif
