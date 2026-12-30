/* What the parts of a new project share (badger/project_new.h): the plan's
 * rules, in project_new.c, and the files it writes, in project_new_files.c. */
#ifndef TB_PROJECT_NEW_INTERNAL_H
#define TB_PROJECT_NEW_INTERNAL_H

#include "badger/project_new.h"

#include <stdbool.h>
#include <stddef.h>

/* Bytes enough for a value the plan derives. */
#define TB_PROJECT_VALUE_CAPACITY 1024

struct tb_project_plan
{
    char *working_directory;
    const tb_vcs_registry *vcs;
    int year;
    char *given[TB_PROJECT_FIELD_COUNT];
    char *current[TB_PROJECT_FIELD_COUNT];
    /* What the version-control systems know of the user, asked once. */
    bool asked_user;
    char user_name[TB_PROJECT_VALUE_CAPACITY];
    char user_handle[TB_PROJECT_VALUE_CAPACITY];
    /* Whether --no-scaffold left the examples out. */
    bool no_examples;
    /* The text tb_project_plan_file_text() last made. */
    char *file_text;
};

/* A file under src/project/templates, built into the library by
 * cmake/EmbedProjectTemplates.cmake. A zero follows the bytes. */
typedef struct tb_project_template
{
    const char *path; /* From that directory, with /. */
    const unsigned char *bytes;
    size_t length;
} tb_project_template;

extern const tb_project_template tb_project_templates[];
extern const size_t tb_project_template_count;

/* Makes a file's text, from malloc. */
typedef char *tb_project_text_function(tb_project_plan *plan);

/* A file of a kind of project, and what makes it: a function, or a template.
 * With neither it is the manifest, which the data model writes. */
typedef struct tb_project_file
{
    /* Its name in the project; NULL for the version control's own ignore and
     * attributes files, which its template tells apart. */
    const char *name;
    bool example; /* Left out with --no-scaffold. */
    tb_project_text_function *make;
    const char *template_path;
    const char *bare_path; /* The template with --no-scaffold; NULL for the same. */
} tb_project_file;

/* A kind of project that badger makes: a type in a language. */
typedef struct tb_project_kind
{
    const char *type;
    const char *language;
    const char *name;        /* The default name. */
    const char *description; /* The default description. */
    const char *feature;     /* The runtime's feature it is granted; NULL for none. */
    const tb_project_file *files;
    size_t file_count;
} tb_project_kind;

/* The kinds. The first is the default of `badger new`; the first of a type or
 * of a language is that one's default. */
extern const tb_project_kind tb_project_kinds[];
extern const size_t tb_project_kind_count;

/* The kind of a type and a language; NULL when badger makes none. Either may be
 * NULL, for the first that has the other. */
const tb_project_kind *tb_project_kind_find(const char *type, const char *language);

/* The kind that the plan's type and language are; never NULL. */
const tb_project_kind *tb_project_plan_kind(tb_project_plan *plan);

/* Writes every file of the plan under `root`; false when one cannot be. */
bool tb_project_write_files(tb_project_plan *plan, const char *root);

#endif
