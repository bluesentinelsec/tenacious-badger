#define _CRT_SECURE_NO_WARNINGS /* getenv returns borrowed storage by design. */
/* The key a program's data is obfuscated with (build_internal.h, decision
 * 0022): from a key file, made once; from a password, given or in a file or
 * in BADGER_PACKAGE_PASSWORD; or fresh for one build. Whichever, the runner
 * compiles it in hidden with tb_add_package_key, from a key file in the
 * build's own directory that the build removes when it ends. */
#include "build_internal.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/random.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* The environment variable a password may come from. */
#define TB_BUILD_PASSWORD_VARIABLE "BADGER_PACKAGE_PASSWORD"
/* The key file a project keeps when none is named, made once. */
#define TB_BUILD_DEFAULT_KEY_FILE ".badger/package.key"
/* Hexadecimal digits of a key. */
#define TB_BUILD_KEY_DIGITS (TB_PACKAGE_KEY_SIZE * 2)

static void tb_build_key_hex(const uint8_t key[TB_PACKAGE_KEY_SIZE],
                             char hex[TB_BUILD_KEY_DIGITS + 2])
{
    static const char digits[] = "0123456789abcdef";
    for (size_t index = 0; index < TB_PACKAGE_KEY_SIZE; index++)
    {
        hex[index * 2] = digits[key[index] >> 4];
        hex[index * 2 + 1] = digits[key[index] & 0xf];
    }
    hex[TB_BUILD_KEY_DIGITS] = '\n';
    hex[TB_BUILD_KEY_DIGITS + 1] = '\0';
}

/* The key of a key file, made with a new random key when it is missing;
 * false, said. */
static bool tb_build_key_from_file(tb_build_session *session, const char *path)
{
    size_t size = 0;
    uint8_t *text = tb_build_read_file(path, &size);
    if (text == NULL && !tb_build_is_file(path))
    {
        if (!tb_random_bytes(session->key, sizeof(session->key)))
        {
            tb_build_error(session, "badger build: error: the system gave no random bytes for a "
                                    "key [key]\n");
            return false;
        }
        char hex[TB_BUILD_KEY_DIGITS + 2] = {0};
        tb_build_key_hex(session->key, hex);
        char *directory = tb_str_dup(NULL, path);
        size_t slash = tb_str_length(directory);
        while (slash > 0 && directory[slash - 1] != '/' && directory[slash - 1] != '\\')
        {
            slash--;
        }
        directory[slash == 0 ? 0 : slash - 1] = '\0';
        bool made = (directory[0] == '\0' || tb_build_make_directories(directory)) &&
                    tb_build_write_file(path, hex, TB_BUILD_KEY_DIGITS + 1);
        tb_str_free(NULL, directory);
        if (!made)
        {
            tb_build_error(session,
                           "badger build: error: the key file %s could not be made "
                           "[key]\n",
                           path);
            return false;
        }
        /* Not on standard output, which holds the path of what was built and nothing else. */
        tb_build_error(session, "Made a new package key: %s (keep it; it reads the data)\n", path);
        return true;
    }
    bool parsed = text != NULL && tb_package_key_from_hex((const char *)text, size, session->key);
    tb_free(text);
    if (!parsed)
    {
        tb_build_error(session,
                       "%s:1:1: error: a key file holds the key as 64 hexadecimal "
                       "digits, and nothing else [key]\n",
                       path);
    }
    return parsed;
}

/* The first line of a password file; NULL, said, when it has none. */
static char *tb_build_read_password(tb_build_session *session, const char *path)
{
    size_t size = 0;
    uint8_t *text = tb_build_read_file(path, &size);
    size_t end = 0;
    while (text != NULL && end < size && text[end] != '\n' && text[end] != '\r')
    {
        end++;
    }
    char *password = text == NULL || end == 0 ? NULL : tb_str_sub(NULL, (const char *)text, 0, end);
    tb_free(text);
    if (password == NULL)
    {
        tb_build_error(session,
                       "%s:1:1: error: a password file's first line is the password, "
                       "and this one has none [key]\n",
                       path);
    }
    return password;
}

/* How many of the flags that give a key were given; false, said, for more than one. */
static bool tb_build_key_sources(tb_build_session *session, size_t *given)
{
    const tb_build_files *const files = &session->options->files;
    *given = (files->key_file != NULL ? 1u : 0u) + (files->password != NULL ? 1u : 0u) +
             (files->password_file != NULL ? 1u : 0u) + (files->random_key ? 1u : 0u);
    if (*given > 1)
    {
        tb_build_error(session, "badger build: error: give one of --key-file, --password, "
                                "--password-file and --random-key [key]\n");
        return false;
    }
    return true;
}

bool tb_build_write_key(tb_build_session *session, const char *path)
{
    char hex[TB_BUILD_KEY_DIGITS + 2] = {0};
    size_t size = 0;
    uint8_t *const kept = tb_build_is_file(path) ? tb_build_read_file(path, &size) : NULL;
    bool written = true;

    tb_build_key_hex(session->key, hex);
    /* One that is there already is left as it is, with its time, which builds go by. */
    if (kept == NULL || size != TB_BUILD_KEY_DIGITS + 1 || memcmp(kept, hex, size) != 0)
    {
        written = tb_build_write_file(path, hex, TB_BUILD_KEY_DIGITS + 1);
    }
    memset(hex, 0, sizeof(hex));
    tb_free(kept);
    if (!written)
    {
        tb_build_error(session, "badger build: error: %s could not be written [key]\n", path);
    }
    return written;
}

bool tb_build_hand_key_to_runner(tb_build_session *session)
{
    if (!session->obfuscate)
    {
        return true;
    }
    session->key_file = tb_build_join(session->work, "package.key");
    return tb_build_make_directories(session->work) &&
           tb_build_write_key(session, session->key_file);
}

/* A key for this build and no other. False, said. */
static bool tb_build_key_at_random(tb_build_session *session)
{
    if (!tb_random_bytes(session->key, sizeof(session->key)))
    {
        /* coverage-off: only a system with no source of random bytes gives none */
        tb_build_error(session, "badger build: error: the system gave no random bytes for a "
                                "key [key]\n");
        return false;
        /* coverage-on */
    }
    tb_build_error(session, "Obfuscating with a random key: ship the program and its data "
                            "together\n");
    return true;
}

/* The key of the password that was given. False, said. */
static bool tb_build_key_of_password(tb_build_session *session)
{
    const tb_build_files *const files = &session->options->files;
    char *const password = files->password != NULL
                               ? tb_str_dup(NULL, files->password)
                               : tb_build_read_password(session, files->password_file);
    if (password == NULL)
    {
        return false;
    }
    tb_package_key_from_password(password, session->key);
    memset(password, 0, tb_str_length(password));
    tb_str_free(NULL, password);
    return true;
}

int tb_build_resolve_key(tb_build_session *session)
{
    const tb_build_files *const files = &session->options->files;
    const char *const environment = getenv(TB_BUILD_PASSWORD_VARIABLE);
    size_t given = 0;
    bool good = true;

    if (!tb_build_key_sources(session, &given))
    {
        return TB_BUILD_EXIT_USAGE;
    }
    session->obfuscate = files->obfuscate || given > 0 || session->project.obfuscate;
    if (files->data != TB_BUILD_DATA_DEFAULT)
    {
        session->project.data = files->data;
    }
    if (!session->obfuscate)
    {
        return TB_BUILD_EXIT_SUCCESS;
    }
    if (files->random_key)
    {
        good = tb_build_key_at_random(session);
    }
    else if (files->password != NULL || files->password_file != NULL)
    {
        good = tb_build_key_of_password(session);
    }
    else if (files->key_file == NULL && environment != NULL && environment[0] != '\0')
    {
        tb_package_key_from_password(environment, session->key);
    }
    else
    {
        char *const path = files->key_file == NULL
                               ? tb_build_join(session->directory, TB_BUILD_DEFAULT_KEY_FILE)
                               : tb_str_dup(NULL, files->key_file);
        good = tb_build_key_from_file(session, path);
        tb_str_free(NULL, path);
    }
    return good ? TB_BUILD_EXIT_SUCCESS : TB_BUILD_EXIT_FAILURE;
}
