/* Dependencies: minimal version selection, as Go's. Every version reached is
 * a node of a graph, every dependency a request of one node for another;
 * each package gets the highest version any node asks for, and the build is
 * what the root reaches through the versions selected. */
#include "dependencies_internal.h"

#include "badger/array.h"
#include "badger/assert.h"
#include "badger/engine_version.h"
#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/runtime.h"
#include "badger/sort.h"
#include "badger/str.h"

#include <string.h>

/* A request made by the root, or by a floor a retraction set. */
#define TB_SELECT_ROOT ((size_t)-1)

/* A version of a package reached. */
typedef struct tb_select_node
{
    const char *module;
    const char *version;
    tb_semver semver;
    const char *replacement; /* The directory it is taken from; NULL for none. */
    const tb_dependency_manifest *manifest;
    bool expanded;
} tb_select_node;

/* One node, or the root, asking for a version of a package. */
typedef struct tb_select_request
{
    size_t from; /* The node asking, or TB_SELECT_ROOT. */
    bool root_test;
    const char *module;
    const char *version;
    tb_semver semver;
    const tb_dependency *dependency; /* NULL for a floor. */
} tb_select_request;

/* A version a package may not be below: a retracted version passed over. */
typedef struct tb_select_floor
{
    const char *module;
    const char *version;
    const char *note;
} tb_select_floor;

/* The versions of a package there are, asked once. */
typedef struct tb_select_versions
{
    const char *module;
    tb_array *versions; /* const char *, kept in the arena. */
} tb_select_versions;

/* A package's selected version, by module. */
typedef struct tb_select_choice
{
    const char *module;
    size_t node; /* The node of the version selected. */
    bool live;
    bool shipped;
} tb_select_choice;

struct tb_dependency_selection
{
    tb_arena *arena;
    tb_dependency_selected *packages;
    size_t count;
};

typedef struct tb_select_work
{
    const tb_dependency_manifest *root;
    const tb_dependency_graph *graph;
    const tb_dependency_select_options *options;
    tb_dependency_scope platform;
    tb_arena *arena;
    tb_array *nodes;    /* tb_select_node */
    tb_array *requests; /* tb_select_request */
    tb_array *floors;   /* tb_select_floor */
    tb_array *known;    /* tb_select_versions */
    tb_array *choices;  /* tb_select_choice */
    char *message;
    size_t capacity;
} tb_select_work;

static tb_select_node *tb_select_node_at(const tb_select_work *work, size_t index)
{
    return TB_ARRAY_AT(work->nodes, tb_select_node, index);
}

static tb_select_request *tb_select_request_at(const tb_select_work *work, size_t index)
{
    return TB_ARRAY_AT(work->requests, tb_select_request, index);
}

/* The directory the root's `replace` takes a package from; NULL for none. */
static const char *tb_select_replacement(const tb_select_work *work, const char *module)
{
    for (size_t index = 0; index < work->root->replacement_count; index++)
    {
        if (tb_str_equal(work->root->replacements[index].module, module))
        {
            return work->root->replacements[index].directory;
        }
    }
    return NULL;
}

/* The node of a version of a package, made when it is new. A package taken
 * from a directory has one node, whatever the version asked. */
static size_t tb_select_node_of(tb_select_work *work, const char *module, const char *version,
                                const tb_semver *semver)
{
    const char *const replacement = tb_select_replacement(work, module);
    tb_select_node node = {0};

    for (size_t index = 0; index < tb_array_length(work->nodes); index++)
    {
        const tb_select_node *const found = tb_select_node_at(work, index);
        if (tb_str_equal(found->module, module) &&
            (replacement != NULL || tb_str_equal(found->version, version)))
        {
            return index;
        }
    }
    node.module = module;
    node.version = version;
    node.semver = *semver;
    node.replacement = replacement;
    (void)tb_array_push(work->nodes, &node);
    return tb_array_length(work->nodes) - 1u;
}

/* Records a request, and reaches the node it names. */
static tb_dependencies_result tb_select_request_add(tb_select_work *work, size_t from,
                                                    const tb_dependency *dependency,
                                                    const char *module, const char *version,
                                                    bool root_test)
{
    tb_select_request request = {0};

    if (tb_semver_parse(version, &request.semver, NULL) != TB_SEMVER_OK)
    {
        if (from == TB_SELECT_ROOT)
        {
            return tb_dependencies_say(TB_DEPENDENCIES_INVALID, work->message, work->capacity,
                                       "the project asks for %s \"%s\", which is not a semantic "
                                       "version",
                                       module, version);
        }
        const tb_select_node *const node = tb_select_node_at(work, from);
        return tb_dependencies_say(TB_DEPENDENCIES_INVALID, work->message, work->capacity,
                                   "%s %s asks for %s \"%s\", which is not a semantic version",
                                   node->module, node->version, module, version);
    }
    request.from = from;
    request.root_test = root_test;
    request.module = module;
    request.version = version;
    request.dependency = dependency;
    (void)tb_array_push(work->requests, &request);
    (void)tb_select_node_of(work, module, version, &request.semver);
    return TB_DEPENDENCIES_OK;
}

/* Whether a dependency of a manifest is followed: always for the build and
 * the platform; for tests only from the root, unless they are left out. */
static bool tb_select_follows(const tb_select_work *work, const tb_dependency *dependency,
                              bool from_root)
{
    if (dependency->scope == TB_DEPENDENCY_SCOPE_BUILD)
    {
        return true;
    }
    if (dependency->scope == TB_DEPENDENCY_SCOPE_TEST)
    {
        return from_root && !work->options->without_tests;
    }
    return dependency->scope == work->platform;
}

/* Reaches every version asked for from the root, and asks each its manifest. */
static tb_dependencies_result tb_select_build_graph(tb_select_work *work)
{
    tb_dependencies_result result = TB_DEPENDENCIES_OK;

    tb_array_clear(work->nodes);
    tb_array_clear(work->requests);
    for (size_t index = 0; index < work->root->dependency_count && result == TB_DEPENDENCIES_OK;
         index++)
    {
        const tb_dependency *const dependency = &work->root->dependencies[index];
        if (tb_select_follows(work, dependency, true))
        {
            result = tb_select_request_add(work, TB_SELECT_ROOT, dependency, dependency->module,
                                           dependency->version,
                                           dependency->scope == TB_DEPENDENCY_SCOPE_TEST);
        }
    }
    for (size_t index = 0; index < tb_array_length(work->floors) && result == TB_DEPENDENCIES_OK;
         index++)
    {
        const tb_select_floor *const floor = TB_ARRAY_AT(work->floors, tb_select_floor, index);
        result =
            tb_select_request_add(work, TB_SELECT_ROOT, NULL, floor->module, floor->version, false);
    }
    for (size_t at = 0; at < tb_array_length(work->nodes) && result == TB_DEPENDENCIES_OK; at++)
    {
        tb_select_node *node = tb_select_node_at(work, at);
        const tb_dependency_manifest *manifest = NULL;

        result = work->graph->manifest(work->graph->context, node->module, node->version,
                                       node->replacement, &manifest, work->message, work->capacity);
        if (result != TB_DEPENDENCIES_OK)
        {
            break;
        }
        node = tb_select_node_at(work, at);
        node->manifest = manifest;
        node->expanded = true;
        for (size_t index = 0; index < manifest->dependency_count && result == TB_DEPENDENCIES_OK;
             index++)
        {
            const tb_dependency *const dependency = &manifest->dependencies[index];
            if (tb_select_follows(work, dependency, false))
            {
                result = tb_select_request_add(work, at, dependency, dependency->module,
                                               dependency->version, false);
            }
        }
    }
    return result;
}

/* Chooses for each package the node of the highest version asked for. */
static void tb_select_choose(tb_select_work *work)
{
    tb_array_clear(work->choices);
    for (size_t at = 0; at < tb_array_length(work->nodes); at++)
    {
        const tb_select_node *const node = tb_select_node_at(work, at);
        tb_select_choice *choice = NULL;

        for (size_t index = 0; index < tb_array_length(work->choices) && choice == NULL; index++)
        {
            tb_select_choice *const found = TB_ARRAY_AT(work->choices, tb_select_choice, index);
            if (tb_str_equal(found->module, node->module))
            {
                choice = found;
            }
        }
        if (choice == NULL)
        {
            const tb_select_choice made = {node->module, at, false, false};
            (void)tb_array_push(work->choices, &made);
            continue;
        }
        if (tb_semver_compare(&node->semver, &tb_select_node_at(work, choice->node)->semver) > 0)
        {
            choice->node = at;
        }
    }
}

static tb_select_choice *tb_select_choice_of(const tb_select_work *work, const char *module)
{
    for (size_t index = 0; index < tb_array_length(work->choices); index++)
    {
        tb_select_choice *const choice = TB_ARRAY_AT(work->choices, tb_select_choice, index);
        if (tb_str_equal(choice->module, module))
        {
            return choice;
        }
    }
    return NULL;
}

/* Whether a request is part of the build: made by the root, or by the
 * version selected of a package that is. */
static bool tb_select_request_live(const tb_select_work *work, const tb_select_request *request)
{
    if (request->from == TB_SELECT_ROOT)
    {
        return true;
    }
    const tb_select_node *const node = tb_select_node_at(work, request->from);
    const tb_select_choice *const choice = tb_select_choice_of(work, node->module);
    return choice != NULL && choice->node == request->from && choice->live;
}

/* Marks what the root reaches through the versions selected: everything,
 * or, with `shipped`, what it reaches without its test dependencies. */
static void tb_select_mark(tb_select_work *work, bool shipped)
{
    bool changed = true;

    while (changed)
    {
        changed = false;
        for (size_t index = 0; index < tb_array_length(work->requests); index++)
        {
            const tb_select_request *const request = tb_select_request_at(work, index);
            tb_select_choice *const choice = tb_select_choice_of(work, request->module);
            bool reached = false;

            /* Every request reached a node, and every node's package has a
             * choice: a request without one is not part of the build. */
            if (choice == NULL || (shipped && request->root_test))
            {
                continue;
            }
            if (request->from == TB_SELECT_ROOT)
            {
                reached = true;
            }
            else
            {
                const tb_select_node *const node = tb_select_node_at(work, request->from);
                const tb_select_choice *const owner = tb_select_choice_of(work, node->module);
                reached = owner != NULL && owner->node == request->from &&
                          (shipped ? owner->shipped : owner->live);
            }
            if (!reached)
            {
                continue;
            }
            if (shipped && !choice->shipped)
            {
                choice->shipped = true;
                changed = true;
            }
            if (!shipped && !choice->live)
            {
                choice->live = true;
                changed = true;
            }
        }
    }
}

/* -------------------------------------------------------------------------
 * Retractions.
 * ------------------------------------------------------------------------- */

static void tb_select_keep_version(void *context, const char *version)
{
    tb_select_work *const work = (tb_select_work *)((void **)context)[0];
    tb_array *const versions = (tb_array *)((void **)context)[1];
    const char *const kept = tb_dependencies_keep(work->arena, version);

    (void)tb_array_push(versions, &kept);
}

/* The versions of a package there are, asked of the graph once. */
static tb_dependencies_result tb_select_versions_of(tb_select_work *work, const char *module,
                                                    const tb_array **versions)
{
    tb_select_versions made = {0};
    void *context[2] = {0};
    tb_dependencies_result result = TB_DEPENDENCIES_OK;

    for (size_t index = 0; index < tb_array_length(work->known); index++)
    {
        const tb_select_versions *const found = TB_ARRAY_AT(work->known, tb_select_versions, index);
        if (tb_str_equal(found->module, module))
        {
            *versions = found->versions;
            return TB_DEPENDENCIES_OK;
        }
    }
    made.module = module;
    made.versions = TB_ARRAY_CREATE(NULL, const char *);
    context[0] = work;
    context[1] = made.versions;
    result = work->graph->versions(work->graph->context, module, tb_select_keep_version, context,
                                   work->message, work->capacity);
    if (result != TB_DEPENDENCIES_OK)
    {
        tb_array_destroy(made.versions);
        return result;
    }
    (void)tb_array_push(work->known, &made);
    *versions = made.versions;
    return TB_DEPENDENCIES_OK;
}

/* The newest version there is: the highest release, or the highest
 * pre-release when there is no release. NULL when there is none. */
static const char *tb_select_newest(const tb_array *versions)
{
    const char *newest = NULL;
    tb_semver best = TB_SEMVER_INIT;
    bool best_release = false;

    for (size_t index = 0; index < tb_array_length(versions); index++)
    {
        const char *const version = *TB_ARRAY_AT(versions, const char *, index);
        tb_semver parsed = TB_SEMVER_INIT;
        if (tb_semver_parse(version, &parsed, NULL) != TB_SEMVER_OK)
        {
            continue;
        }
        const bool release = parsed.prerelease_length == 0;
        if (newest == NULL || (release && !best_release) ||
            (release == best_release && tb_semver_compare(&parsed, &best) > 0))
        {
            newest = version;
            best = parsed;
            best_release = release;
        }
    }
    return newest;
}

/* Why a manifest retracts a version; NULL when it does not. */
static const char *tb_select_retraction(const tb_dependency_manifest *manifest, const char *version)
{
    tb_semver wanted = TB_SEMVER_INIT;

    if (tb_semver_parse(version, &wanted, NULL) != TB_SEMVER_OK)
    {
        return NULL;
    }
    for (size_t index = 0; index < manifest->retraction_count; index++)
    {
        tb_semver retracted = TB_SEMVER_INIT;
        if (tb_semver_parse(manifest->retractions[index].version, &retracted, NULL) ==
                TB_SEMVER_OK &&
            tb_semver_compare(&retracted, &wanted) == 0)
        {
            return manifest->retractions[index].reason;
        }
    }
    return NULL;
}

/* The lowest version above `selected`, of its major, that the newest
 * manifest does not retract; NULL for none. */
static const char *tb_select_next_good(const tb_array *versions, const tb_semver *selected,
                                       const tb_dependency_manifest *newest)
{
    const char *next = NULL;
    tb_semver best = TB_SEMVER_INIT;

    for (size_t index = 0; index < tb_array_length(versions); index++)
    {
        const char *const version = *TB_ARRAY_AT(versions, const char *, index);
        tb_semver parsed = TB_SEMVER_INIT;
        if (tb_semver_parse(version, &parsed, NULL) != TB_SEMVER_OK ||
            parsed.major != selected->major || tb_semver_compare(&parsed, selected) <= 0 ||
            tb_select_retraction(newest, version) != NULL)
        {
            continue;
        }
        if (next == NULL || tb_semver_compare(&parsed, &best) < 0)
        {
            next = version;
            best = parsed;
        }
    }
    return next;
}

/* Passes over every selected version its package's newest manifest
 * retracts, setting a floor at the next good one. `*moved` says whether any
 * floor was set, so that the graph is built again. */
static tb_dependencies_result tb_select_retractions(tb_select_work *work, bool *moved)
{
    *moved = false;
    for (size_t index = 0; index < tb_array_length(work->choices); index++)
    {
        const tb_select_choice *const choice = TB_ARRAY_AT(work->choices, tb_select_choice, index);
        const tb_select_node *const node = tb_select_node_at(work, choice->node);
        const tb_array *versions = NULL;
        const tb_dependency_manifest *newest_manifest = NULL;
        const char *reason = NULL;
        const char *newest = NULL;
        const char *next = NULL;
        tb_dependencies_result result = TB_DEPENDENCIES_OK;

        if (!choice->live || node->replacement != NULL)
        {
            continue;
        }
        if (work->options->lock != NULL)
        {
            const tb_dependency_locked *const locked =
                tb_dependencies_lock_find(work->options->lock, node->module);
            if (locked != NULL && tb_str_equal(locked->version, node->version))
            {
                continue;
            }
        }
        result = tb_select_versions_of(work, node->module, &versions);
        if (result != TB_DEPENDENCIES_OK)
        {
            return result;
        }
        newest = tb_select_newest(versions);
        if (newest == NULL)
        {
            continue;
        }
        result = work->graph->manifest(work->graph->context, node->module, newest, NULL,
                                       &newest_manifest, work->message, work->capacity);
        if (result != TB_DEPENDENCIES_OK)
        {
            return result;
        }
        reason = tb_select_retraction(newest_manifest, node->version);
        if (reason == NULL)
        {
            continue;
        }
        next = tb_select_next_good(versions, &node->semver, newest_manifest);
        if (next == NULL)
        {
            return tb_dependencies_say(TB_DEPENDENCIES_RETRACTED, work->message, work->capacity,
                                       "%s %s is retracted%s%s, and no later version of major "
                                       "%llu is not: ask for another version",
                                       node->module, node->version, reason[0] != '\0' ? ": " : "",
                                       reason, (unsigned long long)node->semver.major);
        }
        char note[TB_DEPENDENCIES_MESSAGE_CAPACITY] = {0};
        (void)tb_fmt_buffer(note, sizeof(note), "%s: %s", node->version,
                            reason[0] != '\0' ? reason : "retracted");
        const tb_select_floor kept = {node->module, next, tb_dependencies_keep(work->arena, note)};
        (void)tb_array_push(work->floors, &kept);
        *moved = true;
    }
    return TB_DEPENDENCIES_OK;
}

/* -------------------------------------------------------------------------
 * The rules of a build.
 * ------------------------------------------------------------------------- */

/* Says who asked for a version: "the project asks for 1.4.0", or
 * "github.com/a/b 1.0.0 asks for 2.1.0". */
static void tb_select_describe(const tb_select_work *work, const tb_select_request *request,
                               char *buffer, size_t capacity)
{
    if (request->from == TB_SELECT_ROOT)
    {
        (void)tb_fmt_buffer(buffer, capacity, "the project asks for %s", request->version);
        return;
    }
    const tb_select_node *const node = tb_select_node_at(work, request->from);
    (void)tb_fmt_buffer(buffer, capacity, "%s %s asks for %s", node->module, node->version,
                        request->version);
}

/* One major version of a package in a program: a request of the build
 * whose major is not the selected version's is refused, naming it and one
 * that asked for the selected major. */
static tb_dependencies_result tb_select_check_majors(tb_select_work *work)
{
    char one[TB_DEPENDENCIES_MESSAGE_CAPACITY] = {0};
    char other[TB_DEPENDENCIES_MESSAGE_CAPACITY] = {0};

    for (size_t index = 0; index < tb_array_length(work->requests); index++)
    {
        const tb_select_request *const request = tb_select_request_at(work, index);
        const tb_select_choice *const choice = tb_select_choice_of(work, request->module);
        const tb_select_request *agreeing = NULL;

        if (choice == NULL || !tb_select_request_live(work, request))
        {
            continue;
        }
        const tb_select_node *const selected = tb_select_node_at(work, choice->node);
        if (selected->replacement != NULL || request->semver.major == selected->semver.major)
        {
            continue;
        }
        for (size_t at = 0; at < tb_array_length(work->requests); at++)
        {
            const tb_select_request *const candidate = tb_select_request_at(work, at);
            if (tb_str_equal(candidate->module, request->module) &&
                candidate->semver.major == selected->semver.major &&
                (agreeing == NULL || tb_select_request_live(work, candidate)))
            {
                agreeing = candidate;
            }
        }
        tb_select_describe(work, request, one, sizeof(one));
        if (agreeing != NULL)
        {
            tb_select_describe(work, agreeing, other, sizeof(other));
        }
        return tb_dependencies_say(TB_DEPENDENCIES_CONFLICT, work->message, work->capacity,
                                   "%s: %s, and %s; one program holds one major version of a "
                                   "package, so ask for versions of one major",
                                   request->module, one, other);
    }
    return TB_DEPENDENCIES_OK;
}

/* A package whose `engine` is above this engine's version is refused. */
static tb_dependencies_result tb_select_check_engine(tb_select_work *work)
{
    const char *const engine = work->options->engine_version != NULL ? work->options->engine_version
                                                                     : tb_runtime_version_string();
    tb_semver current = TB_SEMVER_INIT;

    if (tb_semver_parse(engine, &current, NULL) != TB_SEMVER_OK)
    {
        return tb_dependencies_say(TB_DEPENDENCIES_INVALID, work->message, work->capacity,
                                   "the engine's version \"%s\" is not a semantic version", engine);
    }
    for (size_t index = 0; index < tb_array_length(work->choices); index++)
    {
        const tb_select_choice *const choice = TB_ARRAY_AT(work->choices, tb_select_choice, index);
        const tb_select_node *const node = tb_select_node_at(work, choice->node);
        tb_semver needed = TB_SEMVER_INIT;

        /* The newest engine, one commit's and a directory's have no version to compare. */
        const tb_engine_version kind = tb_engine_version_read(node->manifest->engine);
        if (!choice->live || node->manifest->engine[0] == '\0' ||
            (kind != TB_ENGINE_VERSION_NONE && kind != TB_ENGINE_VERSION_RELEASE))
        {
            continue;
        }
        if (tb_semver_parse(node->manifest->engine, &needed, NULL) != TB_SEMVER_OK)
        {
            return tb_dependencies_say(TB_DEPENDENCIES_INVALID, work->message, work->capacity,
                                       "%s %s needs the engine \"%s\", which is not a semantic "
                                       "version",
                                       node->module, node->version, node->manifest->engine);
        }
        if (tb_semver_compare(&needed, &current) > 0)
        {
            return tb_dependencies_say(TB_DEPENDENCIES_ENGINE_TOO_OLD, work->message,
                                       work->capacity,
                                       "%s %s needs the engine %s or newer, and this is %s: "
                                       "update badger, or ask for an older version of it",
                                       node->module, node->version, node->manifest->engine, engine);
        }
    }
    return TB_DEPENDENCIES_OK;
}

/* Every library an importer names is one the version selected offers. */
static tb_dependencies_result tb_select_check_libraries(tb_select_work *work)
{
    for (size_t index = 0; index < tb_array_length(work->requests); index++)
    {
        const tb_select_request *const request = tb_select_request_at(work, index);
        const tb_dependency *const dependency = request->dependency;
        const tb_select_choice *const choice = tb_select_choice_of(work, request->module);

        if (choice == NULL || dependency == NULL || dependency->library_count == 0 ||
            !tb_select_request_live(work, request))
        {
            continue;
        }
        const tb_select_node *const node = tb_select_node_at(work, choice->node);
        for (size_t name = 0; name < dependency->library_count; name++)
        {
            bool offered = false;
            for (size_t at = 0; at < node->manifest->library_count && !offered; at++)
            {
                offered =
                    tb_str_equal(node->manifest->libraries[at].name, dependency->libraries[name]);
            }
            if (!offered)
            {
                char who[TB_DEPENDENCIES_MESSAGE_CAPACITY] = {0};
                char offers[TB_DEPENDENCIES_MESSAGE_CAPACITY] = {0};
                size_t used = 0;
                tb_select_describe(work, request, who, sizeof(who));
                for (size_t at = 0; at < node->manifest->library_count && used < sizeof(offers);
                     at++)
                {
                    used += tb_fmt_buffer(offers + used, sizeof(offers) - used, "%s%s",
                                          at > 0 ? ", " : "", node->manifest->libraries[at].name);
                }
                return tb_dependencies_say(TB_DEPENDENCIES_NOT_FOUND, work->message, work->capacity,
                                           "%s %s has no library \"%s\" (%s); it offers %s",
                                           node->module, node->version, dependency->libraries[name],
                                           who, offers[0] != '\0' ? offers : "none");
            }
        }
    }
    return TB_DEPENDENCIES_OK;
}

/* -------------------------------------------------------------------------
 * The selection.
 * ------------------------------------------------------------------------- */

static int tb_select_compare_packages(const void *left, const void *right, void *context)
{
    (void)context;
    return tb_str_compare(((const tb_dependency_selected *)left)->module,
                          ((const tb_dependency_selected *)right)->module);
}

/* What the selection says of a package: its kind, its link and its note. */
static void tb_select_describe_package(const tb_select_work *work, const tb_select_choice *choice,
                                       tb_dependency_selected *package)
{
    const tb_select_node *const node = tb_select_node_at(work, choice->node);

    package->module = tb_dependencies_keep(work->arena, node->module);
    package->version = tb_dependencies_keep(work->arena, node->version);
    package->kind = TB_DEPENDENCY_RUBY;
    for (size_t index = 0; index < node->manifest->library_count; index++)
    {
        if (node->manifest->libraries[index].kind == TB_DEPENDENCY_NATIVE)
        {
            package->kind = TB_DEPENDENCY_NATIVE;
        }
    }
    package->link = TB_DEPENDENCY_LINK_STATIC;
    for (size_t index = 0; index < tb_array_length(work->requests); index++)
    {
        const tb_select_request *const request = tb_select_request_at(work, index);
        if (request->dependency != NULL && tb_str_equal(request->module, node->module) &&
            request->dependency->link == TB_DEPENDENCY_LINK_SHARED &&
            tb_select_request_live(work, request))
        {
            package->link = TB_DEPENDENCY_LINK_SHARED;
        }
    }
    package->replacement =
        node->replacement != NULL ? tb_dependencies_keep(work->arena, node->replacement) : NULL;
    package->skipped = NULL;
    for (size_t index = 0; index < tb_array_length(work->floors); index++)
    {
        const tb_select_floor *const floor = TB_ARRAY_AT(work->floors, tb_select_floor, index);
        if (tb_str_equal(floor->module, node->module))
        {
            package->skipped = floor->note;
        }
    }
    package->test_only = !choice->shipped;
    package->manifest = node->manifest;
}

static tb_dependency_selection *tb_select_finish(tb_select_work *work)
{
    tb_dependency_selection *const selection =
        (tb_dependency_selection *)tb_calloc(1, sizeof(*selection));
    size_t live = 0;

    for (size_t index = 0; index < tb_array_length(work->choices); index++)
    {
        live += TB_ARRAY_AT(work->choices, tb_select_choice, index)->live ? 1u : 0u;
    }
    if (live > 0)
    {
        selection->packages =
            (tb_dependency_selected *)tb_calloc(live, sizeof(*selection->packages));
    }
    for (size_t index = 0; index < tb_array_length(work->choices); index++)
    {
        const tb_select_choice *const choice = TB_ARRAY_AT(work->choices, tb_select_choice, index);
        if (choice->live)
        {
            tb_select_describe_package(work, choice, &selection->packages[selection->count]);
            selection->count++;
        }
    }
    if (selection->count > 1)
    {
        tb_sort(selection->packages, selection->count, sizeof(*selection->packages),
                tb_select_compare_packages, NULL);
    }
    /* What the packages' strings live in is the selection's now. */
    selection->arena = work->arena;
    work->arena = NULL;
    return selection;
}

tb_dependencies_result tb_dependencies_select(const tb_dependency_manifest *root,
                                              const tb_dependency_graph *graph,
                                              const tb_dependency_select_options *options,
                                              tb_dependency_selection **selection, char *message,
                                              size_t capacity)
{
    const tb_dependency_select_options defaults = TB_DEPENDENCY_SELECT_OPTIONS_INIT;
    tb_select_work work = {0};
    tb_dependencies_result result = TB_DEPENDENCIES_OK;
    bool moved = true;

    TB_ASSERT(root != NULL && graph != NULL && selection != NULL);
    TB_ASSERT(graph->versions != NULL && graph->manifest != NULL);
    *selection = NULL;
    work.root = root;
    work.graph = graph;
    work.options = options != NULL ? options : &defaults;
    work.platform = tb_dependencies_platform_scope(work.options->platform);
    work.arena = tb_arena_create(TB_DEPENDENCIES_ARENA_CHUNK);
    work.nodes = TB_ARRAY_CREATE(NULL, tb_select_node);
    work.requests = TB_ARRAY_CREATE(NULL, tb_select_request);
    work.floors = TB_ARRAY_CREATE(NULL, tb_select_floor);
    work.known = TB_ARRAY_CREATE(NULL, tb_select_versions);
    work.choices = TB_ARRAY_CREATE(NULL, tb_select_choice);
    work.message = message;
    work.capacity = capacity;
    /* A floor moves a package up, which may reach new versions with
     * retractions of their own: the graph is built until none moves. Each
     * pass moves a package past at least one version, so it ends. */
    while (moved && result == TB_DEPENDENCIES_OK)
    {
        result = tb_select_build_graph(&work);
        if (result == TB_DEPENDENCIES_OK)
        {
            tb_select_choose(&work);
            tb_select_mark(&work, false);
            tb_select_mark(&work, true);
            result = tb_select_retractions(&work, &moved);
        }
    }
    if (result == TB_DEPENDENCIES_OK)
    {
        result = tb_select_check_majors(&work);
    }
    if (result == TB_DEPENDENCIES_OK)
    {
        result = tb_select_check_engine(&work);
    }
    if (result == TB_DEPENDENCIES_OK)
    {
        result = tb_select_check_libraries(&work);
    }
    if (result == TB_DEPENDENCIES_OK)
    {
        *selection = tb_select_finish(&work);
    }
    for (size_t index = 0; index < tb_array_length(work.known); index++)
    {
        tb_array_destroy(TB_ARRAY_AT(work.known, tb_select_versions, index)->versions);
    }
    tb_array_destroy(work.nodes);
    tb_array_destroy(work.requests);
    tb_array_destroy(work.floors);
    tb_array_destroy(work.known);
    tb_array_destroy(work.choices);
    tb_arena_destroy(work.arena);
    return result;
}

void tb_dependencies_selection_destroy(tb_dependency_selection *selection)
{
    if (selection == NULL)
    {
        return;
    }
    tb_free(selection->packages);
    tb_arena_destroy(selection->arena);
    tb_free(selection);
}

size_t tb_dependencies_selection_count(const tb_dependency_selection *selection)
{
    TB_ASSERT(selection != NULL);
    return selection->count;
}

const tb_dependency_selected *tb_dependencies_selection_at(const tb_dependency_selection *selection,
                                                           size_t index)
{
    TB_ASSERT(selection != NULL && index < selection->count);
    return &selection->packages[index];
}

const tb_dependency_selected *tb_dependencies_selection_find(
    const tb_dependency_selection *selection, const char *module)
{
    TB_ASSERT(selection != NULL && module != NULL);
    for (size_t index = 0; index < selection->count; index++)
    {
        if (tb_str_equal(selection->packages[index].module, module))
        {
            return &selection->packages[index];
        }
    }
    return NULL;
}
