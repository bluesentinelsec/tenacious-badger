/* The records a data browser shows: an inventory of parts, generated or
 * read from a file, with the rules of each field, their order by any
 * column, and their text as comma-separated values. It knows nothing of the
 * GUI: a table asks it for the cells it draws. */
#ifndef DEMO_DATA_STORE_H
#define DEMO_DATA_STORE_H

#include "badger/stream.h"
#include "badger/text.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The fields of a record, in the order of a table's columns. */
typedef enum data_column
{
    DATA_COLUMN_ID,
    DATA_COLUMN_NAME,
    DATA_COLUMN_CATEGORY,
    DATA_COLUMN_QUANTITY,
    DATA_COLUMN_PRICE,
    DATA_COLUMN_COUNT
} data_column;

#define DATA_NAME_SIZE 24
#define DATA_CATEGORY_COUNT 6

typedef struct data_record
{
    uint32_t id;
    char name[DATA_NAME_SIZE];
    int32_t category; /* an index of data_category_names */
    int32_t quantity;
    double price;
} data_record;

typedef struct data_store
{
    data_record *records;
    size_t count;
    size_t capacity;
    uint32_t next_id;
} data_store;

/* The names of the columns, and of the categories. */
const char *data_column_name(data_column column);
const char *data_category_name(int32_t category);

/* Make a store of generated records, the same for the same seed. */
void data_store_generate(data_store *store, size_t count, uint64_t seed);
void data_store_free(data_store *store);

/* A cell's text, written into a buffer. */
tb_text data_store_cell(const data_store *store, size_t row, data_column column, char *buffer,
                        size_t capacity);

/* The order of two rows by a column: numbers as numbers, text as text. */
int data_store_compare(const data_store *store, size_t left, size_t right, data_column column);

/* Set a cell from text, as a user types it. false leaves the record as it
 * was and says why: an id is never changed; a name is 1 to 23 bytes; a
 * category is one of the names; a quantity is a whole number from 0 to
 * 1,000,000; a price is a number from 0 to 1,000,000. */
bool data_store_set(data_store *store, size_t row, data_column column, tb_text text,
                    const char **reason);

/* Add a record with a new id at the end; returns its row. */
size_t data_store_add(data_store *store);

/* Remove the rows given, in any order; returns how many were removed. */
size_t data_store_remove(data_store *store, const size_t *rows, size_t count);

/* Write every record as comma-separated values under a heading line. */
bool data_store_export(const data_store *store, tb_stream *sink);

/* Replace the records with those of comma-separated text, as
 * data_store_export() writes it. false leaves the store as it was, and
 * says which line was wrong and why. */
bool data_store_import(data_store *store, tb_text text, size_t *line, const char **reason);

#endif
