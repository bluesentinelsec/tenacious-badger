/* What the sources of images of light share. */
#ifndef TB_HDR_INTERNAL_H
#define TB_HDR_INTERNAL_H

#include "badger/hdr.h"

struct tb_hdr
{
    tb_allocator allocator;
    tb_vec3 *pixels;
    uint32_t width;
    uint32_t height;
};

/* Make an image of no light, or NULL when there is no memory for it. */
tb_hdr *tb_hdr_try_create(uint32_t width, uint32_t height, const tb_allocator *allocator);

#endif
