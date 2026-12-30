/* The records a data browser shows: see data_store.h. */
#include "data_store.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/rng.h"
#include "badger/str.h"

#include <string.h>

#define DATA_MOST_QUANTITY 1000000
#define DATA_MOST_PRICE 1000000.0

static const char *const data_column_names[DATA_COLUMN_COUNT] = {"ID", "Name", "Category",
                                                                 "Quantity", "Price"};

static const char *const data_category_names[DATA_CATEGORY_COUNT] = {
    "Bearing", "Fastener", "Gear", "Housing", "Seal", "Spring"};

static const char *const data_materials[] = {"Steel",    "Brass",  "Nylon",  "Bronze",
                                             "Titanium", "Rubber", "Carbon", "Copper"};

const char *data_column_name(data_column column)
{
    return (int32_t)column >= 0 && column < DATA_COLUMN_COUNT ? data_column_names[column] : "";
}

const char *data_category_name(int32_t category)
{
    return category >= 0 && category < DATA_CATEGORY_COUNT ? data_category_names[category] : "";
}

static void data_store_reserve(data_store *store, size_t count)
{
    if (count > store->capacity)
    {
        store->capacity = count > store->capacity * 2 ? count : store->capacity * 2;
        store->records = (data_record *)tb_realloc_array(store->records, store->capacity,
                                                         sizeof(*store->records));
    }
}

void data_store_generate(data_store *store, size_t count, uint64_t seed)
{
    tb_rng rng = {0};

    *store = TB_LITERAL(data_store){.next_id = 1};
    tb_rng_seed(&rng, seed);
    data_store_reserve(store, count);
    for (size_t index = 0; index < count; index++)
    {
        data_record *const record = &store->records[index];
        const int32_t category = (int32_t)tb_rng_below(&rng, DATA_CATEGORY_COUNT);
        const char *const material =
            data_materials[tb_rng_below(&rng, sizeof(data_materials) / sizeof(data_materials[0]))];

        *record = TB_LITERAL(data_record){.id = store->next_id,
                                          .category = category,
                                          .quantity = (int32_t)tb_rng_below(&rng, 5000),
                                          .price = (double)tb_rng_below(&rng, 100000) / 100.0};
        (void)tb_fmt_buffer(record->name, sizeof(record->name), "%s %s %u", material,
                            data_category_names[category],
                            (unsigned)tb_rng_below(&rng, 900) + 100u);
        store->next_id++;
    }
    store->count = count;
}

void data_store_free(data_store *store)
{
    tb_free(store->records);
    *store = TB_LITERAL(data_store){0};
}

tb_text data_store_cell(const data_store *store, size_t row, data_column column, char *buffer,
                        size_t capacity)
{
    if (row >= store->count || capacity == 0)
    {
        return tb_text_make("", 0);
    }
    const data_record *const record = &store->records[row];
    switch (column)
    {
    case DATA_COLUMN_ID:
        (void)tb_fmt_buffer(buffer, capacity, "%u", record->id);
        break;
    case DATA_COLUMN_NAME:
        return tb_text_from_cstr(record->name);
    case DATA_COLUMN_CATEGORY:
        return tb_text_from_cstr(data_category_name(record->category));
    case DATA_COLUMN_QUANTITY:
        (void)tb_fmt_buffer(buffer, capacity, "%d", record->quantity);
        break;
    case DATA_COLUMN_PRICE:
        (void)tb_fmt_buffer(buffer, capacity, "%.2f", record->price);
        break;
    case DATA_COLUMN_COUNT:
        return tb_text_make("", 0);
    }
    return tb_text_from_cstr(buffer);
}

static int data_compare_numbers(double left, double right)
{
    return left < right ? -1 : (left > right ? 1 : 0);
}

int data_store_compare(const data_store *store, size_t left, size_t right, data_column column)
{
    const data_record *const a = &store->records[left];
    const data_record *const b = &store->records[right];

    switch (column)
    {
    case DATA_COLUMN_ID:
        return data_compare_numbers((double)a->id, (double)b->id);
    case DATA_COLUMN_NAME:
        return tb_str_compare(a->name, b->name);
    case DATA_COLUMN_CATEGORY:
        return tb_str_compare(data_category_name(a->category), data_category_name(b->category));
    case DATA_COLUMN_QUANTITY:
        return data_compare_numbers((double)a->quantity, (double)b->quantity);
    case DATA_COLUMN_PRICE:
        return data_compare_numbers(a->price, b->price);
    case DATA_COLUMN_COUNT:
        break;
    }
    return 0;
}

/* Text without the spaces around it. */
static tb_text data_trim(tb_text text)
{
    while (text.length > 0 && (text.bytes[0] == ' ' || text.bytes[0] == '\t'))
    {
        text.bytes++;
        text.length--;
    }
    while (text.length > 0 &&
           (text.bytes[text.length - 1] == ' ' || text.bytes[text.length - 1] == '\t' ||
            text.bytes[text.length - 1] == '\r'))
    {
        text.length--;
    }
    return text;
}

/* A number written as digits, with a point and two more at most when
 * `fraction`: what a quantity and a price are typed as. */
static bool data_read_number(tb_text text, bool fraction, double *value)
{
    double whole = 0.0;
    double part = 0.0;
    double scale = 1.0;
    size_t at = 0;
    size_t digits = 0;

    while (at < text.length && text.bytes[at] >= '0' && text.bytes[at] <= '9')
    {
        whole = whole * 10.0 + (double)(text.bytes[at] - '0');
        at++;
        digits++;
        if (digits > 9)
        {
            return false;
        }
    }
    if (fraction && at < text.length && text.bytes[at] == '.')
    {
        at++;
        while (at < text.length && text.bytes[at] >= '0' && text.bytes[at] <= '9')
        {
            scale *= 10.0;
            part += (double)(text.bytes[at] - '0') / scale;
            at++;
            digits++;
        }
    }
    if (digits == 0 || at != text.length)
    {
        return false;
    }
    *value = whole + part;
    return true;
}

static bool data_refuse(const char **reason, const char *why)
{
    if (reason != NULL)
    {
        *reason = why;
    }
    return false;
}

bool data_store_set(data_store *store, size_t row, data_column column, tb_text text,
                    const char **reason)
{
    const tb_text typed = data_trim(text);
    double number = 0.0;

    if (row >= store->count)
    {
        return data_refuse(reason, "There is no such row.");
    }
    data_record *const record = &store->records[row];
    switch (column)
    {
    case DATA_COLUMN_ID:
        return data_refuse(reason, "An id is never changed.");
    case DATA_COLUMN_NAME:
        if (typed.length == 0)
        {
            return data_refuse(reason, "A name cannot be empty.");
        }
        if (typed.length >= DATA_NAME_SIZE)
        {
            return data_refuse(reason, "A name is 23 characters at most.");
        }
        for (size_t at = 0; at < typed.length; at++)
        {
            if (typed.bytes[at] == ',' || typed.bytes[at] == '"' || typed.bytes[at] == '\n')
            {
                return data_refuse(reason, "A name has no comma, quote or line break.");
            }
        }
        memcpy(record->name, typed.bytes, typed.length);
        record->name[typed.length] = '\0';
        return true;
    case DATA_COLUMN_CATEGORY:
        for (int32_t category = 0; category < DATA_CATEGORY_COUNT; category++)
        {
            if (tb_text_equal(typed, tb_text_from_cstr(data_category_names[category])))
            {
                record->category = category;
                return true;
            }
        }
        return data_refuse(reason, "That is not one of the categories.");
    case DATA_COLUMN_QUANTITY:
        if (!data_read_number(typed, false, &number) || number > (double)DATA_MOST_QUANTITY)
        {
            return data_refuse(reason, "A quantity is a whole number from 0 to 1,000,000.");
        }
        record->quantity = (int32_t)number;
        return true;
    case DATA_COLUMN_PRICE:
        if (!data_read_number(typed, true, &number) || number > DATA_MOST_PRICE)
        {
            return data_refuse(reason, "A price is a number from 0 to 1,000,000.");
        }
        record->price = number;
        return true;
    case DATA_COLUMN_COUNT:
        break;
    }
    return data_refuse(reason, "There is no such column.");
}

size_t data_store_add(data_store *store)
{
    data_store_reserve(store, store->count + 1);
    data_record *const record = &store->records[store->count];

    *record = TB_LITERAL(data_record){.id = store->next_id};
    (void)tb_fmt_buffer(record->name, sizeof(record->name), "New part %u", record->id);
    store->next_id++;
    store->count++;
    return store->count - 1;
}

size_t data_store_remove(data_store *store, const size_t *rows, size_t count)
{
    size_t kept = 0;
    size_t removed = 0;

    if (count == 0)
    {
        return 0;
    }
    /* Mark, then close the gaps in one pass: the rows are in any order. */
    bool *const gone = (bool *)tb_calloc(store->count > 0 ? store->count : 1, sizeof(*gone));
    for (size_t index = 0; index < count; index++)
    {
        if (rows[index] < store->count && !gone[rows[index]])
        {
            gone[rows[index]] = true;
            removed++;
        }
    }
    for (size_t row = 0; row < store->count; row++)
    {
        if (!gone[row])
        {
            store->records[kept] = store->records[row];
            kept++;
        }
    }
    store->count = kept;
    tb_free(gone);
    return removed;
}

bool data_store_export(const data_store *store, tb_stream *sink)
{
    char line[160] = {0};
    static const char heading[] = "id,name,category,quantity,price\n";

    if (tb_stream_write_all(sink, heading, sizeof(heading) - 1) != TB_STREAM_OK)
    {
        return false;
    }
    for (size_t row = 0; row < store->count; row++)
    {
        const data_record *const record = &store->records[row];
        const size_t written =
            tb_fmt_buffer(line, sizeof(line), "%u,%s,%s,%d,%.2f\n", record->id, record->name,
                          data_category_name(record->category), record->quantity, record->price);

        if (tb_stream_write_all(sink, line, written) != TB_STREAM_OK)
        {
            return false;
        }
    }
    return true;
}

/* The next field of a line of comma-separated values. */
static tb_text data_next_field(tb_text *line)
{
    size_t length = 0;

    while (length < line->length && line->bytes[length] != ',')
    {
        length++;
    }
    const tb_text field = tb_text_make(line->bytes, length);
    const size_t skip = length < line->length ? length + 1 : length;
    line->bytes += skip;
    line->length -= skip;
    return field;
}

static bool data_import_line(data_store *into, tb_text line, const char **reason)
{
    static const data_column order[] = {DATA_COLUMN_NAME, DATA_COLUMN_CATEGORY,
                                        DATA_COLUMN_QUANTITY, DATA_COLUMN_PRICE};
    double id = 0.0;
    const tb_text id_field = data_trim(data_next_field(&line));

    if (!data_read_number(id_field, false, &id) || id < 1.0)
    {
        return data_refuse(reason, "An id is a whole number from 1.");
    }
    const size_t row = data_store_add(into);
    into->records[row].id = (uint32_t)id;
    for (size_t index = 0; index < sizeof(order) / sizeof(order[0]); index++)
    {
        if (!data_store_set(into, row, order[index], data_next_field(&line), reason))
        {
            return false;
        }
    }
    if (line.length > 0)
    {
        return data_refuse(reason, "A line has five fields.");
    }
    if (into->records[row].id >= into->next_id)
    {
        into->next_id = into->records[row].id + 1;
    }
    return true;
}

bool data_store_import(data_store *store, tb_text text, size_t *line, const char **reason)
{
    data_store read = {.next_id = 1};
    size_t number = 0;
    size_t begin = 0;

    for (size_t at = 0; at <= text.length; at++)
    {
        if (at < text.length && text.bytes[at] != '\n')
        {
            continue;
        }
        const tb_text one = data_trim(tb_text_make(text.bytes + begin, at - begin));
        begin = at + 1;
        number++;
        /* The first line is the headings; a line of nothing is skipped. */
        if (number == 1 || one.length == 0)
        {
            continue;
        }
        if (!data_import_line(&read, one, reason))
        {
            if (line != NULL)
            {
                *line = number;
            }
            data_store_free(&read);
            return false;
        }
    }
    data_store_free(store);
    *store = read;
    return true;
}
