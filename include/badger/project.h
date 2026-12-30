/** @file project.h
 * @brief A project: its `project.json` loaded and checked, its content
 * mounted, its defaults of settings layered, and the scene it starts in.
 *
 * A project file is a `badger-project` document of the data model
 * (badger/data.h, `docs/data-model.md`). This module is the boot path that
 * reads one: a game or an application loads its project, mounts what it
 * names into a VFS, puts its defaults of settings under the player's, and
 * starts in its first scene. An export checks the same project, and every
 * scene it names, for the export stage.
 *
 * @par Threading
 * Externally synchronized: a project is used by one thread at a time, the
 * one that boots the game. Its registry is only read.
 */
#ifndef TB_PROJECT_H
#define TB_PROJECT_H

#include "badger/api.h"
#include "badger/data.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct tb_vfs;
struct tb_settings;

/** @brief The name of a project's file in its directory. */
#define TB_PROJECT_FILE_NAME "project.json"

/** @brief Why a project could not be used. */
typedef enum tb_project_result
{
    TB_PROJECT_OK,           /**< Success. */
    TB_PROJECT_INVALID,      /**< The file, or a file it names, has errors; see the diagnostics. */
    TB_PROJECT_NOT_FOUND,    /**< There is no project file in the directory. */
    TB_PROJECT_INPUT_FAILED, /**< A file could not be read. */
    TB_PROJECT_MOUNT_FAILED  /**< A directory or package it names could not be mounted. */
} tb_project_result;

/** @brief How to load a project. Zero-initialize for a release build run. */
typedef struct tb_project_options
{
    tb_data_stage stage; /**< What the project is checked for. */
    /** A development build: its content is the directories of
     * `content.mounts`, and `settings.development` layers over the defaults;
     * otherwise the packages of `content.packages`, and `settings.release`. */
    bool development;
} tb_project_options;

/** @brief A loaded project. Opaque. */
typedef struct tb_project tb_project;

/**
 * @brief Load a project from its directory: read `project.json`, and check it
 * for the stage.
 * @param registry Required; with the engine's types (tb_data_register_engine())
 * and the game's; it must outlive the project.
 * @param directory Required; the project's directory, as an absolute path: a relative one is
 * NOT_FOUND. Copied.
 * @param options Optional.
 * @param[out] project Required; the project on success, the caller's to release with
 * tb_project_destroy(); NULL otherwise.
 * @param diagnostics Optional; every error and warning is added to it.
 * @return OK; NOT_FOUND; INPUT_FAILED; or INVALID.
 */
TB_API tb_project_result tb_project_load(const tb_data_registry *registry, const char *directory,
                                         const tb_project_options *options, tb_project **project,
                                         tb_data_diagnostics *diagnostics);

/** @brief Release a project. @param project A project, or NULL to do nothing. */
TB_API void tb_project_destroy(tb_project *project);

/**
 * @brief The project file's document, to read any key of it.
 * @param project Required.
 * @return The document, the project's; it lives as long as the project. Never NULL.
 */
TB_API tb_data_document *tb_project_document(tb_project *project);

/** @brief The project's `id`. @param project Required.
 * @return Valid as long as the project. Never NULL. */
TB_API const char *tb_project_id(const tb_project *project);

/** @brief The project's `name`. @param project Required.
 * @return Valid as long as the project. Never NULL. */
TB_API const char *tb_project_name(const tb_project *project);

/**
 * @brief The project's `type`: "app", "tool", "library" or "plugin"
 * (decision 0010); a version 1 project's `kind` migrates to it.
 * @param project Required.
 * @return Valid as long as the project. Never NULL.
 * @par Threading As the project.
 */
TB_API const char *tb_project_type(const tb_project *project);

/**
 * @brief The project's `language`: "c", "cpp" or "ruby" (decision 0056); a
 * project of version 3 or before is in "ruby".
 * @param project Required.
 * @return Valid as long as the project. Never NULL.
 * @par Threading As the project.
 */
TB_API const char *tb_project_language(const tb_project *project);

/** @brief Whether the project's `type` is `app`: a game or a GUI application,
 * as opposed to a tool, a library or a plugin. @param project Required.
 * @return false for any other type. */
TB_API bool tb_project_is_application(const tb_project *project);

/**
 * @brief How many features the project's `features` grants (decision 0009).
 * @param project Required.
 * @return The count; 0 when it grants none.
 * @par Threading As the project.
 */
TB_API size_t tb_project_feature_count(const tb_project *project);

/**
 * @brief A feature the project's `features` grants, by its name, such as
 * "console", in the file's order. Whether the engine knows it, and carries
 * it, badger/script.h's tb_script_features_check() says.
 * @param project Required. @param index Below tb_project_feature_count().
 * @return Valid as long as the project. Never NULL.
 * @par Threading As the project.
 */
TB_API const char *tb_project_feature(const tb_project *project, size_t index);

/**
 * @brief The scene the project starts in: its flow's initial state's scene,
 * or else `startup.scene`.
 * @param project Required.
 * @return The scene's VFS path, `/Game/Scenes/title.scene.json`; valid as long as the project.
 * Never NULL.
 */
TB_API const char *tb_project_start_scene(const tb_project *project);

/**
 * @brief Mount the project's content into a VFS: in development, each of
 * `content.mounts`, a directory relative to the project's; in a release,
 * each of `content.packages`.
 * @param project Required. @param vfs Required; mounted into.
 * @param key The packages' key, 32 bytes, or NULL for packages not obfuscated.
 * @param diagnostics Optional; a mount that fails is reported at its value.
 * @return OK, or MOUNT_FAILED with what was mounted before it left mounted.
 */
TB_API tb_project_result tb_project_mount(const tb_project *project, struct tb_vfs *vfs,
                                          const uint8_t *key, tb_data_diagnostics *diagnostics);

/**
 * @brief Put the project's defaults of settings into the settings' default
 * file layer, under the player's own: `settings.defaults`, then
 * `settings.development` or `settings.release` over them.
 *
 * Each value is as its setting takes it: a boolean, a number, or a choice or
 * text as a string.
 * @param project Required. @param settings Required; the game's, with its settings added.
 * @param diagnostics Optional; a setting not there, or a value it refuses,
 * is reported at its value, and the others are applied.
 * @return OK, or INVALID when any was refused.
 */
TB_API tb_project_result tb_project_apply_settings(const tb_project *project,
                                                   struct tb_settings *settings,
                                                   tb_data_diagnostics *diagnostics);

/**
 * @brief Check a project and every scene it names, its start-up scene, its
 * flow's and its persistent scenes, for a stage, with every file they name
 * required to be in a VFS: what an export checks before it packages.
 * @param project Required. @param vfs Required; the project's content mounted.
 * @param stage What to check for; usually #TB_DATA_STAGE_EXPORT.
 * @param diagnostics Optional.
 * @return OK, or INVALID.
 */
TB_API tb_project_result tb_project_check(tb_project *project, struct tb_vfs *vfs,
                                          tb_data_stage stage, tb_data_diagnostics *diagnostics);

/**
 * @brief Name a result: "ok", "mount failed".
 * @param result Any value.
 * @return A string with static storage duration; "unknown result" for none. Never NULL.
 * @par Threading Thread-safe.
 */
TB_API const char *tb_project_result_name(tb_project_result result);

#endif
