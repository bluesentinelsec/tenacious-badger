/* `badger release` (badger/project_release.h): a project's version tagged and pushed, and the
 * packages that were built of a tag published by its forge. */
#include "build_internal.h"

#include "badger/forge.h"
#include "badger/project_release.h"
#include "badger/vcs.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/semver.h"
#include "badger/str.h"
#include "badger/text.h"
#include "badger/text_builder.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Where `badger package` puts packages, from the project's directory, and what they end in. */
#define TB_RELEASE_PACKAGES "out/dist"
#define TB_RELEASE_SUMS "SHA256SUMS"
#define TB_RELEASE_SUM_ENDING ".sha256"

/* The workflow that a tag starts, as `badger new --ci github` writes it. */
#define TB_RELEASE_WORKFLOW ".github/workflows/release.yml"

#define TB_RELEASE_DIGITS 64

/* A release: a session for the project and what is said, and the tables it goes through. */
typedef struct tb_build_release
{
    tb_build_options options; /* What the session's parts read. */
    tb_build_session session;
    const tb_vcs_backend *vcs;
    const tb_forge *forge;
    char *tag;       /* Of the version the manifest says. */
    bool prerelease; /* The version has a suffix. */
} tb_build_release;

/* Reads the project and its version. False, said. */
static bool tb_release_begin(tb_build_release *release, const tb_project_release_options *options)
{
    tb_build_session *const session = &release->session;
    tb_semver version = TB_SEMVER_INIT;

    TB_ASSERT(options != NULL && options->directory != NULL);
    release->options.directory = options->directory;
    release->options.console = options->console;
    release->options.color = options->color;
    release->vcs = options->vcs != NULL ? options->vcs : tb_vcs_git();
    release->forge = options->forge != NULL ? options->forge : tb_forge_github();
    tb_build_session_begin(session, &release->options);
    session->releases = true;
    if (!tb_build_load_project(session))
    {
        return false;
    }
    /* The manifest was refused already if its version is not a semantic one. */
    (void)tb_semver_parse(session->project.version, &version, NULL);
    release->prerelease = version.prerelease_length > 0;
    release->tag = tb_str_cat(NULL, "v", session->project.version);
    return true;
}

static void tb_release_end(tb_build_release *release)
{
    tb_build_flush(&release->session);
    tb_str_free(NULL, release->tag);
    tb_build_session_release(&release->session);
}

/* A line of what is done, on the error stream: the output has only the tag or the address. */
static void tb_release_say(const tb_build_release *release, char *text)
{
    tb_build_echo(&release->session, text, tb_str_length(text));
    tb_str_free(NULL, text);
}

/* -------------------------------------------------------------------------
 * The tag.
 * ------------------------------------------------------------------------- */

/* Looks for the tag among those a repository has. */
typedef struct tb_release_search
{
    const char *tag;
    bool found;
} tb_release_search;

static void tb_release_visit(void *context, const char *tag, const char *commit)
{
    tb_release_search *const search = (tb_release_search *)context;
    (void)commit;
    search->found = search->found || tb_str_equal(tag, search->tag);
}

/* That what is committed is all there is, and has somewhere to go. False, said. */
static bool tb_release_check_repository(const tb_build_release *release,
                                        const tb_vcs_repository *repository)
{
    const tb_build_session *const session = &release->session;
    const char *const name = release->vcs->name;

    if (!repository->is_root)
    {
        tb_build_error(session,
                       "badger release: error: the project is not the root of its %s repository, "
                       "whose tags are of all that it holds [repository]\n",
                       name);
        return false;
    }
    if (repository->changed[0] != '\0')
    {
        tb_build_error(session,
                       "badger release: error: %s is not committed, and a release is of what is: "
                       "commit every change first [changes]\n",
                       repository->changed);
        return false;
    }
    if (repository->branch[0] == '\0')
    {
        tb_build_error(session,
                       "badger release: error: no branch is checked out: switch to the one that "
                       "is released [branch]\n");
        return false;
    }
    if (repository->remote[0] == '\0')
    {
        tb_build_error(session,
                       "badger release: error: the repository has no remote named origin to push "
                       "to: `gh repo create --source . --push` makes one on GitHub [remote]\n");
        return false;
    }
    return true;
}

/* That the version is not released yet. False, said. */
static bool tb_release_check_new(const tb_build_release *release, const char *remote)
{
    const tb_build_session *const session = &release->session;
    tb_release_search search = {.tag = release->tag};
    char message[TB_VCS_MESSAGE_CAPACITY] = {0};

    if (!release->vcs->list_tags(release->vcs->context, remote, tb_release_visit, &search, message,
                                 sizeof(message)))
    {
        tb_build_error(session, "badger release: error: %s [remote]\n", message);
        return false;
    }
    if (search.found)
    {
        tb_build_error(session,
                       "project.json:1:1: error: %s is released already: raise "
                       "\"project_version\", and commit it [version]\n",
                       release->tag);
        return false;
    }
    return true;
}

/* What becomes of the tag once it is there. */
static void tb_release_say_next(const tb_build_release *release)
{
    const tb_build_session *const session = &release->session;
    char *const workflow = tb_build_join(session->directory, TB_RELEASE_WORKFLOW);
    tb_release_say(release,
                   tb_build_is_file(workflow)
                       ? tb_fmt_string(NULL,
                                       "%s builds, tests and packages it on each system, then "
                                       "publishes it: see Actions in the repository\n",
                                       release->forge->label)
                       : tb_fmt_string(NULL,
                                       "No %s publishes it: badger new --ci github writes "
                                       "one\n",
                                       TB_RELEASE_WORKFLOW));
    tb_str_free(NULL, workflow);
}

/* Tags the project, which was read, and pushes. False, said. */
static bool tb_release_tag(const tb_build_release *release, bool dry_run)
{
    const tb_build_session *const session = &release->session;
    const tb_vcs_backend *const vcs = release->vcs;
    tb_vcs_repository repository = TB_ZERO;
    char message[TB_VCS_MESSAGE_CAPACITY] = {0};

    if (vcs->describe == NULL || vcs->push_tag == NULL || vcs->list_tags == NULL)
    {
        tb_build_error(session, "badger release: error: %s has no tags to release by [vcs]\n",
                       vcs->name);
        return false;
    }
    if (!vcs->describe(vcs->context, session->directory, &repository, message, sizeof(message)))
    {
        tb_build_error(session, "badger release: error: %s [repository]\n", message);
        return false;
    }
    if (!tb_release_check_repository(release, &repository) ||
        !tb_release_check_new(release, repository.remote))
    {
        return false;
    }
    if (dry_run)
    {
        tb_release_say(release, tb_fmt_string(NULL, "Would tag %s and push it, and %s, to %s\n",
                                              release->tag, repository.branch, repository.remote));
        return true;
    }
    char *const text =
        tb_fmt_string(NULL, "%s %s", session->project.name, session->project.version);
    const bool pushed = vcs->push_tag(vcs->context, session->directory, repository.branch,
                                      release->tag, text, message, sizeof(message));
    tb_str_free(NULL, text);
    if (!pushed)
    {
        tb_build_error(session, "badger release: error: %s [push]\n", message);
        return false;
    }
    tb_release_say(release, tb_fmt_string(NULL, "Tagged %s, and pushed it with %s to %s\n",
                                          release->tag, repository.branch, repository.remote));
    tb_release_say_next(release);
    return true;
}

int tb_project_release(const tb_project_release_options *options, char **tag)
{
    tb_build_release release = TB_ZERO;
    const bool tagged =
        tb_release_begin(&release, options) && tb_release_tag(&release, options->dry_run);

    if (tag != NULL)
    {
        *tag = tagged ? tb_str_dup(NULL, release.tag) : NULL;
    }
    tb_release_end(&release);
    return tagged ? TB_BUILD_EXIT_SUCCESS : TB_BUILD_EXIT_FAILURE;
}

/* -------------------------------------------------------------------------
 * The packages.
 * ------------------------------------------------------------------------- */

/* That a tag is the version's. False, said. */
static bool tb_release_is_tag(const tb_build_release *release, const char *tag)
{
    TB_ASSERT(tag != NULL);
    if (tb_str_equal(tag, release->tag))
    {
        return true;
    }
    tb_build_error(&release->session,
                   "project.json:1:1: error: the tag is %s, and \"project_version\" says %s: "
                   "badger release tags the version that is there [version]\n",
                   tag, release->tag);
    return false;
}

int tb_project_release_check(const tb_project_release_options *options, const char *tag)
{
    tb_build_release release = TB_ZERO;
    const bool good = tb_release_begin(&release, options) && tb_release_is_tag(&release, tag);
    tb_release_end(&release);
    return good ? TB_BUILD_EXIT_SUCCESS : TB_BUILD_EXIT_FAILURE;
}

/* The folders that are beside the archives have what the archives do. */
static bool tb_release_skip(const char *name, bool is_directory)
{
    (void)name;
    return is_directory;
}

/* Compares a package with the checksum beside it, if there is one, and adds its line to the
 * sums. False, said. */
static bool tb_release_sum(const tb_build_release *release, const char *directory, const char *name,
                           tb_text_builder *sums)
{
    const tb_build_session *const session = &release->session;
    char *const path = tb_build_join(directory, name);
    char *const beside = tb_str_cat(NULL, path, TB_RELEASE_SUM_ENDING);
    char hex[TB_RELEASE_DIGITS + 1] = {0};
    size_t size = 0;
    size_t said_size = 0;
    uint8_t *const bytes = tb_build_read_file(path, &size);
    uint8_t *const said = tb_build_is_file(beside) ? tb_build_read_file(beside, &said_size) : NULL;
    bool good = bytes != NULL;

    if (!good)
    {
        tb_build_error(session, "badger release: error: %s could not be read [package]\n", path);
        goto cleanup;
    }
    tb_build_sha256_hex(bytes, size, hex);
    good = said == NULL || (said_size >= TB_RELEASE_DIGITS &&
                            tb_text_equal(tb_text_make((const char *)said, TB_RELEASE_DIGITS),
                                          tb_text_make(hex, TB_RELEASE_DIGITS)));
    if (!good)
    {
        tb_build_error(session,
                       "badger release: error: %s is not what its checksum, beside it, was made "
                       "of [package]\n",
                       path);
        goto cleanup;
    }
    tb_text_builder_append_format(sums, "%s  %s\n", hex, name);
cleanup:
    tb_free(said);
    tb_free(bytes);
    tb_str_free(NULL, beside);
    tb_str_free(NULL, path);
    return good;
}

/* This version's packages, by their paths from the project, with one file of the checksums of
 * all, which is written. False, said. */
static bool tb_release_collect(const tb_build_release *release, tb_build_strings *files)
{
    const tb_build_session *const session = &release->session;
    char *const directory = tb_build_join(session->directory, TB_RELEASE_PACKAGES);
    char *const sums_path = tb_build_join(directory, TB_RELEASE_SUMS);
    char *const begins =
        tb_fmt_string(NULL, "%s-%s-", session->project.binary, session->project.version);
    tb_build_strings names = {0};
    tb_text_builder sums = {0};
    size_t links = 0;
    bool good = true;

    tb_text_builder_init(&sums, NULL);
    if (tb_build_is_directory(directory))
    {
        (void)tb_build_list_files(directory, tb_release_skip, &names, &links);
    }
    for (size_t index = 0; index < names.count && good; index++)
    {
        const char *const name = names.items[index];
        if (tb_str_starts_with(name, begins) &&
            (tb_str_ends_with(name, ".zip") || tb_str_ends_with(name, ".tar.gz")))
        {
            good = tb_release_sum(release, directory, name, &sums);
            tb_build_strings_push_owned(files,
                                        tb_fmt_string(NULL, "%s/%s", TB_RELEASE_PACKAGES, name));
        }
    }
    if (good && files->count == 0)
    {
        tb_build_error(session,
                       "badger release: error: %s has no package of %s %s: badger package makes "
                       "one [package]\n",
                       TB_RELEASE_PACKAGES, session->project.binary, session->project.version);
        good = false;
    }
    char *const text = tb_text_builder_finish_cstr(&sums, NULL);
    if (good && !tb_build_write_file(sums_path, text, tb_str_length(text)))
    {
        tb_build_error(session, "badger release: error: %s could not be written [output]\n",
                       sums_path);
        good = false;
    }
    tb_build_strings_push(files, TB_RELEASE_PACKAGES "/" TB_RELEASE_SUMS);
    tb_str_free(NULL, text);
    tb_build_strings_release(&names);
    tb_str_free(NULL, begins);
    tb_str_free(NULL, sums_path);
    tb_str_free(NULL, directory);
    return good;
}

/* Has the forge make the release. False, said. */
static bool tb_release_publish(const tb_build_release *release,
                               const tb_project_release_options *options,
                               const tb_build_strings *files, char *url, size_t capacity)
{
    const tb_build_session *const session = &release->session;
    const tb_forge *const forge = release->forge;
    char message[TB_FORGE_MESSAGE_CAPACITY] = {0};
    char *const title =
        tb_fmt_string(NULL, "%s %s", session->project.name, session->project.version);
    const tb_forge_release published = {.directory = session->directory,
                                        .tag = release->tag,
                                        .title = title,
                                        .notes_file = options->notes_file,
                                        .files = (const char *const *)files->items,
                                        .file_count = files->count,
                                        .is_prerelease = release->prerelease};
    const bool made = forge->release != NULL && forge->release(forge->context, &published, url,
                                                               capacity, message, sizeof(message));
    if (!made)
    {
        tb_build_error(session, "badger release: error: %s [forge]\n",
                       forge->release != NULL ? message : "this forge has no releases");
    }
    tb_str_free(NULL, title);
    return made;
}

int tb_project_release_publish(const tb_project_release_options *options, const char *tag,
                               char **url)
{
    tb_build_release release = TB_ZERO;
    tb_build_strings files = {0};
    char where[TB_FORGE_MESSAGE_CAPACITY] = {0};
    bool good = tb_release_begin(&release, options) && tb_release_is_tag(&release, tag) &&
                tb_release_collect(&release, &files);

    for (size_t index = 0; index < files.count && good; index++)
    {
        tb_release_say(&release, tb_fmt_string(NULL, "%s %s\n",
                                               options->dry_run ? "Would publish" : "Publishing",
                                               files.items[index]));
    }
    tb_build_flush(&release.session);
    if (good && !options->dry_run)
    {
        good = tb_release_publish(&release, options, &files, where, sizeof(where));
    }
    if (url != NULL)
    {
        *url = good && !options->dry_run ? tb_str_dup(NULL, where) : NULL;
    }
    tb_build_strings_release(&files);
    tb_release_end(&release);
    return good ? TB_BUILD_EXIT_SUCCESS : TB_BUILD_EXIT_FAILURE;
}
