/* Putting a new project on its forge: which repository its module path names, and the
 * commit, the repository and the push, with what to do when one of them fails. */
#include "project_new_internal.h"

#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/str.h"
#include "badger/text.h"

/* Bytes enough for a path the plan makes. */
#define TB_PROJECT_PATH_CAPACITY 4096

bool tb_project_plan_uses_forge(const tb_project_plan *plan)
{
    const char *const given = plan->given[TB_PROJECT_FIELD_GITHUB];
    return given != NULL && !tb_str_equal(given, "none");
}

const char *tb_project_plan_forge_user(tb_project_plan *plan)
{
    if (!plan->asked_forge)
    {
        plan->asked_forge = true;
        if (!plan->forge->user(plan->forge->context, plan->forge_user, sizeof(plan->forge_user)))
        {
            plan->forge_user[0] = '\0';
        }
    }
    return plan->forge_user;
}

bool tb_project_plan_forge_path(tb_project_plan *plan, char *buffer, size_t capacity)
{
    const char *const module = tb_project_plan_get(plan, TB_PROJECT_FIELD_MODULE);
    tb_text_splitter elements = tb_text_split(tb_text_from_cstr(module), TB_TEXT("/"));
    tb_text host = {0};
    tb_text owner = {0};
    tb_text name = {0};
    tb_text more = {0};

    if (!tb_text_split_next(&elements, &host) || !tb_text_split_next(&elements, &owner) ||
        !tb_text_split_next(&elements, &name) || tb_text_split_next(&elements, &more) ||
        !tb_text_equal(host, tb_text_from_cstr(plan->forge->host)))
    {
        return false;
    }
    if (!tb_project_plan_given(plan, TB_PROJECT_FIELD_MODULE) &&
        tb_project_plan_forge_user(plan)[0] == '\0')
    {
        /* The owner is a guess: the forge knows whose it is, once it is asked. */
        return tb_fmt_buffer(buffer, capacity, "%.*s", (int)name.length, name.bytes) < capacity;
    }
    return tb_fmt_buffer(buffer, capacity, "%.*s/%.*s", (int)owner.length, owner.bytes,
                         (int)name.length, name.bytes) < capacity;
}

tb_project_publish_result tb_project_plan_publish(tb_project_plan *plan, char *message,
                                                  size_t capacity)
{
    char directory[TB_PROJECT_PATH_CAPACITY] = {0};
    char path[TB_PROJECT_VALUE_CAPACITY] = {0};
    char commit[TB_PROJECT_VALUE_CAPACITY] = {0};
    char url[TB_PROJECT_VALUE_CAPACITY] = {0};
    char why[TB_FORGE_MESSAGE_CAPACITY] = {0};
    char command[TB_PROJECT_VALUE_CAPACITY] = {0};

    TB_ASSERT(plan != NULL && message != NULL && capacity > 0);
    TB_ASSERT_MSG(tb_project_plan_uses_forge(plan), "the plan puts the project on no forge");
    message[0] = '\0';
    const tb_forge *const forge = plan->forge;
    const tb_vcs_backend *const backend =
        plan->written_in != NULL ? tb_vcs_find(plan->vcs, plan->written_in) : NULL;
    if (backend == NULL || backend->commit_all == NULL ||
        !tb_project_destination(plan, directory, sizeof(directory)) ||
        !tb_project_plan_forge_path(plan, path, sizeof(path)))
    {
        (void)tb_fmt_buffer(message, capacity, "%s takes no project of this version control.",
                            forge->label);
        return TB_PROJECT_PUBLISH_FAILED;
    }
    const tb_forge_repository repository = {
        .directory = directory,
        .path = path,
        .description = tb_project_plan_get(plan, TB_PROJECT_FIELD_DESCRIPTION),
        .is_public = tb_str_equal(tb_project_plan_get(plan, TB_PROJECT_FIELD_GITHUB), "public")};
    const bool workflows = !tb_str_equal(tb_project_plan_get(plan, TB_PROJECT_FIELD_CI), "none");

    forge->command(forge->context, &repository, command, sizeof(command));
    (void)tb_fmt_buffer(commit, sizeof(commit), "Create %s",
                        tb_project_plan_get(plan, TB_PROJECT_FIELD_NAME));
    /* The commit first, whatever the forge says: what is left to do is then one command. */
    if (!backend->commit_all(backend->context, directory, commit, why, sizeof(why)))
    {
        (void)tb_fmt_buffer(message, capacity,
                            "%s\n  The project is made, and is not on %s. Commit it, then run in "
                            "it:\n    %s",
                            why, forge->label, command);
        return TB_PROJECT_PUBLISH_FAILED;
    }
    if (!forge->ready(forge->context, workflows, why, sizeof(why)))
    {
        (void)tb_fmt_buffer(message, capacity,
                            "%s\n  The project is made and committed, and is not on %s. Then run "
                            "in it:\n    %s",
                            why, forge->label, command);
        return TB_PROJECT_PUBLISH_UNREADY;
    }
    if (forge->create(forge->context, &repository, url, sizeof(url), why, sizeof(why)))
    {
        (void)tb_fmt_buffer(message, capacity, "%s", url);
        return TB_PROJECT_PUBLISH_OK;
    }
    if (url[0] != '\0')
    {
        (void)tb_fmt_buffer(message, capacity,
                            "%s\n  %s was made, and the project was not pushed to it. Once that is "
                            "put right, run in the project:\n    git push --set-upstream origin "
                            "HEAD",
                            why, url);
        return TB_PROJECT_PUBLISH_FAILED;
    }
    (void)tb_fmt_buffer(message, capacity,
                        "%s\n  The project is made and committed, and is not on %s. Once that is "
                        "put right, run in it:\n    %s",
                        why, forge->label, command);
    return TB_PROJECT_PUBLISH_FAILED;
}
