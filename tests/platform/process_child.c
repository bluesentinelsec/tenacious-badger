/* A program for tests/platform/process_run_test.c to run, in standard C but
 * for what it asks the engine of its own streams. Its first argument says what it
 * does:
 *
 *   echo ARGUMENTS...   each argument on its own line, in brackets
 *   exit CODE           exit with CODE
 *   streams             "out" to standard output and "err" to standard error
 *   flood BYTES         BYTES of 'o' to standard output and of 'e' to
 *                       standard error, interleaved
 *   read FILE           the contents of FILE, relative to where it started
 *   env NAME            the value of NAME, or "(unset)"
 *   input               how many bytes standard input held, as "read N"
 *   discarded           exit with 1 when standard output is discarded, and 2
 *                       more when standard error is
 *   spin                run until it is ended */
#include "badger/process.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Bytes written at a time by flood. */
#define CHILD_FLOOD_CHUNK 1024

static int child_echo(int count, char **values)
{
    for (int index = 2; index < count; index++)
    {
        (void)printf("[%s]\n", values[index]);
    }
    return 0;
}

static int child_flood(long bytes)
{
    char out[CHILD_FLOOD_CHUNK];
    char err[CHILD_FLOOD_CHUNK];
    long written = 0;

    memset(out, 'o', sizeof(out));
    memset(err, 'e', sizeof(err));
    while (written < bytes)
    {
        const long left = bytes - written;
        const size_t chunk = left < CHILD_FLOOD_CHUNK ? (size_t)left : CHILD_FLOOD_CHUNK;
        (void)fwrite(out, 1, chunk, stdout);
        (void)fwrite(err, 1, chunk, stderr);
        written += (long)chunk;
    }
    return 0;
}

static int child_read(const char *path)
{
    FILE *const file = fopen(path, "rb");
    int character = 0;

    if (file == NULL)
    {
        (void)printf("(missing)");
        return 1;
    }
    while ((character = fgetc(file)) != EOF)
    {
        (void)putchar(character);
    }
    (void)fclose(file);
    return 0;
}

static int child_input(void)
{
    long count = 0;
    while (fgetc(stdin) != EOF)
    {
        count++;
    }
    (void)printf("read %ld", count);
    return 0;
}

static _Noreturn void child_spin(void)
{
    for (;;)
    {
    }
}

int main(int count, char **values)
{
    const char *const verb = count > 1 ? values[1] : "";
    const char *const first = count > 2 ? values[2] : "";

    if (strcmp(verb, "echo") == 0)
    {
        return child_echo(count, values);
    }
    if (strcmp(verb, "exit") == 0)
    {
        return atoi(first);
    }
    if (strcmp(verb, "streams") == 0)
    {
        (void)fputs("out", stdout);
        (void)fputs("err", stderr);
        return 0;
    }
    if (strcmp(verb, "flood") == 0)
    {
        return child_flood(atol(first));
    }
    if (strcmp(verb, "read") == 0)
    {
        return child_read(first);
    }
    if (strcmp(verb, "env") == 0)
    {
        const char *const value = getenv(first);
        (void)printf("%s", value != NULL ? value : "(unset)");
        return 0;
    }
    if (strcmp(verb, "input") == 0)
    {
        return child_input();
    }
    if (strcmp(verb, "discarded") == 0)
    {
        return (tb_process_is_discarded(TB_PROCESS_OUTPUT) ? 1 : 0) +
               (tb_process_is_discarded(TB_PROCESS_ERROR) ? 2 : 0);
    }
    if (strcmp(verb, "spin") == 0)
    {
        child_spin();
    }
    (void)fprintf(stderr, "process_child: unknown verb '%s'\n", verb);
    return 64;
}
