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
#include "badger/sha256.h"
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
/* What a password is hashed after, as cmake/BadgerPackageKey.cmake does. */
#define TB_BUILD_KEY_LABEL "Tenacious Badger package key v1:"
/* Hexadecimal digits of a key. */
#define TB_BUILD_KEY_DIGITS (TB_PACKAGE_KEY_SIZE * 2)

static int tb_build_hex_value(char digit)
{
    if (digit >= '0' && digit <= '9')
    {
        return digit - '0';
    }
    if (digit >= 'a' && digit <= 'f')
    {
        return digit - 'a' + 10;
    }
    if (digit >= 'A' && digit <= 'F')
    {
        return digit - 'A' + 10;
    }
    return -1;
}

/* The key in 64 hexadecimal digits at the start of `text`, before its line
 * ends; false when it holds anything else. */
static bool tb_build_parse_key(const char *text, size_t length, uint8_t key[TB_PACKAGE_KEY_SIZE])
{
    size_t end = 0;
    while (end < length && text[end] != '\n' && text[end] != '\r')
    {
        end++;
    }
    if (end != TB_BUILD_KEY_DIGITS)
    {
        return false;
    }
    for (size_t index = 0; index < TB_PACKAGE_KEY_SIZE; index++)
    {
        int high = tb_build_hex_value(text[index * 2]);
        int low = tb_build_hex_value(text[index * 2 + 1]);
        if (high < 0 || low < 0)
        {
            return false;
        }
        key[index] = (uint8_t)(high * 16 + low);
    }
    return true;
}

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

/* The key from a password: SHA-256 of the label and the password. */
static void tb_build_key_from_password(const char *password, uint8_t key[TB_PACKAGE_KEY_SIZE])
{
    tb_sha256_state hash = TB_ZERO;
    tb_sha256_init(&hash);
    tb_sha256_update(&hash, TB_BUILD_KEY_LABEL, sizeof(TB_BUILD_KEY_LABEL) - 1);
    tb_sha256_update(&hash, password, tb_str_length(password));
    tb_sha256_final(&hash, key);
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
        tb_build_say(session, "Made a new package key: %s (keep it; it reads the data)\n", path);
        return true;
    }
    bool parsed = text != NULL && tb_build_parse_key((const char *)text, size, session->key);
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

/* Says that a key was given to a build that does not obfuscate. */
static int tb_build_key_unused(tb_build_session *session, const char *flag)
{
    tb_build_error(session,
                   "badger build: error: %s gives a key, but the data is not obfuscated: "
                   "add --obfuscate, or \"obfuscate\": true under \"build\" in "
                   "project.json [key]\n",
                   flag);
    return TB_BUILD_EXIT_USAGE;
}

/* The flag that gave a key. */
static const char *tb_build_key_flag(const tb_build_options *options)
{
    if (options->random_key)
    {
        return "--random-key";
    }
    if (options->password != NULL)
    {
        return "--password";
    }
    if (options->key_file != NULL)
    {
        return "--key-file";
    }
    return "--password-file";
}

/* Which source the key comes from: the flags', or else the environment's,
 * or else the default key file; false, said, for more than one flag. */
static bool tb_build_key_sources(tb_build_session *session, size_t *given)
{
    const tb_build_options *options = session->options;
    *given = (options->key_file != NULL ? 1u : 0u) + (options->password != NULL ? 1u : 0u) +
             (options->password_file != NULL ? 1u : 0u) + (options->random_key ? 1u : 0u);
    if (*given > 1)
    {
        tb_build_error(session, "badger build: error: give one of --key-file, --password, "
                                "--password-file and --random-key [key]\n");
        return false;
    }
    return true;
}

/* Writes the key where the runner reads it to compile it in; false, said. */
static bool tb_build_hand_key_to_runner(tb_build_session *session)
{
    char hex[TB_BUILD_KEY_DIGITS + 2] = {0};
    tb_build_key_hex(session->key, hex);
    session->key_file = tb_build_join(session->work, "package.key");
    bool written = tb_build_make_directories(session->work) &&
                   tb_build_write_file(session->key_file, hex, TB_BUILD_KEY_DIGITS + 1);
    memset(hex, 0, sizeof(hex));
    if (!written)
    {
        tb_build_error(session, "badger build: error: %s could not be written [key]\n",
                       session->key_file);
    }
    return written;
}

int tb_build_resolve_key(tb_build_session *session)
{
    const tb_build_options *options = session->options;
    size_t given = 0;
    if (!tb_build_key_sources(session, &given))
    {
        return TB_BUILD_EXIT_USAGE;
    }
    session->obfuscate = options->obfuscate || session->project.obfuscate;
    if (options->data != TB_BUILD_DATA_DEFAULT)
    {
        session->project.data = options->data;
    }
    if (!session->obfuscate)
    {
        if (given == 0)
        {
            return TB_BUILD_EXIT_SUCCESS;
        }
        return tb_build_key_unused(session, tb_build_key_flag(options));
    }
    const char *environment = getenv(TB_BUILD_PASSWORD_VARIABLE);
    bool good = true;
    if (options->random_key)
    {
        good = tb_random_bytes(session->key, sizeof(session->key));
        if (!good)
        {
            tb_build_error(session, "badger build: error: the system gave no random bytes for a "
                                    "key [key]\n");
        }
        else
        {
            tb_build_say(session, "Obfuscating with a random key: ship the program and its data "
                                  "together\n");
        }
    }
    else if (options->password != NULL || options->password_file != NULL)
    {
        char *password = options->password != NULL
                             ? tb_str_dup(NULL, options->password)
                             : tb_build_read_password(session, options->password_file);
        good = password != NULL;
        if (good)
        {
            tb_build_key_from_password(password, session->key);
            memset(password, 0, tb_str_length(password));
            tb_str_free(NULL, password);
        }
    }
    else if (options->key_file == NULL && environment != NULL && environment[0] != '\0')
    {
        tb_build_key_from_password(environment, session->key);
    }
    else
    {
        const char *named = options->key_file;
        char *path = named == NULL ? tb_build_join(session->directory, TB_BUILD_DEFAULT_KEY_FILE)
                                   : tb_str_dup(NULL, named);
        good = tb_build_key_from_file(session, path);
        tb_str_free(NULL, path);
    }
    if (good && tb_build_hand_key_to_runner(session))
    {
        return TB_BUILD_EXIT_SUCCESS;
    }
    return TB_BUILD_EXIT_FAILURE;
}
