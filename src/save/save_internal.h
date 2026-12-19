/* What the save store is, for its own source. The productivity layer in
 * save_games.c does not include this: it is written with badger/save.h's
 * public functions alone. */
#ifndef TB_SAVE_INTERNAL_H
#define TB_SAVE_INTERNAL_H

#include "badger/save.h"

struct tb_save_store
{
    tb_save_storage storage;
    char *directory; /* NULL on a storage of the caller's. */
    uint32_t version;
    size_t maximum_bytes;
    bool no_backup;
    uint64_t sequence;   /* The greatest of its saves, once `sequence_known`. */
    bool sequence_known; /* The store's saves were looked through for it. */
};

#endif
