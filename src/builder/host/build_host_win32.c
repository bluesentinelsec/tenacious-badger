#define _CRT_SECURE_NO_WARNINGS /* getenv returns borrowed storage by design. */
/* How Windows builds a program (build_internal.h): MSVC, found with
 * vswhere, which every Visual Studio and its Build Tools install, driven by
 * CMake's Visual Studio generator, so no developer prompt is needed; the
 * program's version resources and icon; and its signature, made as it links
 * with the user's own self-signed identity (cmake/WindowsSigning.cmake). */
#include "../build_internal.h"

#include "badger/fmt.h"
#include "badger/memory.h"
#include "badger/semver.h"
#include "badger/str.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>

/* Where Visual Studio's installer keeps vswhere, under Program Files (x86). */
#define TB_BUILD_VSWHERE "Microsoft Visual Studio\\Installer\\vswhere.exe"
/* The workload of MSVC for x64 and ARM64 alike. */
#define TB_BUILD_VC_COMPONENT "Microsoft.VisualStudio.Component.VC.Tools.x86.x64"
/* The CMake Visual Studio installs, under its installation. */
#define TB_BUILD_VS_CMAKE "Common7\\IDE\\CommonExtensions\\Microsoft\\CMake\\CMake\\bin\\cmake.exe"
/* Turns signing off when it is "0"; and names a certificate of one's own. */
#define TB_BUILD_SIGN_VARIABLE "BADGER_WINDOWS_SIGN"
#define TB_BUILD_THUMBPRINT_VARIABLE "BADGER_WINDOWS_SIGNING_THUMBPRINT"
/* What signs a program, in the directory the engine is installed in. */
#define TB_BUILD_SIGN_INSTALLED "lib/cmake/TenaciousBadger/Sign-Binary.ps1"
#define TB_BUILD_SIGN_SOURCE "scripts/windows/Sign-Binary.ps1"

static const tb_build_host_info tb_build_windows = {"windows",
                                                    ".exe",
                                                    "bin",
                                                    "",
                                                    ".dll",
                                                    true,
                                                    false,
                                                    "windows-" TB_BUILD_HOST_ARCH,
                                                    TB_BUILD_DESKTOP_RESOURCES};

const tb_build_host_info *tb_build_host(void)
{
    return &tb_build_windows;
}

/* The first line of text, copied. */
static char *tb_build_first_line(const char *text)
{
    size_t end = 0;
    while (text[end] != '\0' && text[end] != '\r' && text[end] != '\n')
    {
        end++;
    }
    return tb_str_sub(NULL, text, 0, end);
}

/* Asks vswhere for a property of the newest Visual Studio with MSVC; NULL
 * when there is none. */
static char *tb_build_vswhere(const char *vswhere, const char *property)
{
    const char *const arguments[] = {
        "-latest",   "-products", "*",    "-requires", TB_BUILD_VC_COMPONENT,
        "-property", property,    "-utf8"};
    char *text = tb_build_capture(vswhere, arguments, sizeof(arguments) / sizeof(arguments[0]));
    if (text == NULL)
    {
        return NULL;
    }
    char *line = tb_build_first_line(text);
    tb_str_free(NULL, text);
    if (line[0] == '\0')
    {
        tb_str_free(NULL, line);
        return NULL;
    }
    return line;
}

/* The generator of a Visual Studio's major version; NULL for one CMake's
 * default generator should choose. */
static const char *tb_build_generator_of(const char *version)
{
    if (tb_str_starts_with(version, "16."))
    {
        return "Visual Studio 16 2019";
    }
    if (tb_str_starts_with(version, "17."))
    {
        return "Visual Studio 17 2022";
    }
    if (tb_str_starts_with(version, "18."))
    {
        return "Visual Studio 18 2026";
    }
    return NULL;
}

static bool tb_build_no_msvc(const tb_build_session *session)
{
    tb_build_error(session,
                   "badger build: error: no C compiler was found: install Visual Studio 2022 or "
                   "later, or its Build Tools, from https://visualstudio.microsoft.com/downloads, "
                   "with the workload \"Desktop development with C++\" [toolchain]\n");
    return false;
}

bool tb_build_host_find_compiler(tb_build_session *session)
{
    const char *program_files = getenv("ProgramFiles(x86)");
    if (program_files == NULL)
    {
        program_files = "C:\\Program Files (x86)";
    }
    char *vswhere = tb_build_join(program_files, TB_BUILD_VSWHERE);
    char *installation = tb_build_vswhere(vswhere, "installationPath");
    char *version = installation == NULL ? NULL : tb_build_vswhere(vswhere, "installationVersion");
    tb_str_free(NULL, vswhere);
    if (installation == NULL || version == NULL)
    {
        tb_str_free(NULL, installation);
        tb_str_free(NULL, version);
        return tb_build_no_msvc(session);
    }
    tb_build_toolchain *toolchain = &session->toolchain;
    const char *generator = tb_build_generator_of(version);
    toolchain->generator = generator == NULL ? NULL : tb_str_dup(NULL, generator);
    toolchain->platform =
        tb_str_dup(NULL, tb_str_ends_with(tb_build_host_target(), "arm64") ? "ARM64" : "x64");
    toolchain->identity = tb_fmt_string(NULL, "msvc %s", version);
    /* CMake on PATH comes first; Visual Studio's own is there when it is not. */
    static const char *const version_argument[] = {"--version"};
    char *on_path = tb_build_capture("cmake", version_argument, 1);
    char *bundled = tb_build_join(installation, TB_BUILD_VS_CMAKE);
    if (on_path == NULL && tb_build_is_file(bundled))
    {
        toolchain->cmake = bundled;
        bundled = NULL;
    }
    tb_str_free(NULL, bundled);
    tb_str_free(NULL, on_path);
    tb_str_free(NULL, installation);
    tb_str_free(NULL, version);
    return true;
}

/* Text for a string of a resource script: quotes doubled, and nothing that
 * ends the line. */
static char *tb_build_rc_text(const char *text)
{
    const char *source = text == NULL ? "" : text;
    char *escaped = tb_str_dup(NULL, "");
    for (size_t index = 0; source[index] != '\0'; index++)
    {
        const char c = source[index];
        char *longer = NULL;
        if (c == '"')
        {
            longer = tb_str_cat(NULL, escaped, "\"\"");
        }
        else if (c == '\n' || c == '\r')
        {
            longer = tb_str_cat(NULL, escaped, " ");
        }
        else if (c == '\\')
        {
            /* A path's separator, which a resource script reads as an escape. */
            longer = tb_str_cat(NULL, escaped, "/");
        }
        else
        {
            longer = tb_fmt_string(NULL, "%s%c", escaped, c);
        }
        tb_str_free(NULL, escaped);
        escaped = longer;
    }
    return escaped;
}

/* The icon the program carries: the project's PNG made into one, or
 * badger's; NULL when neither can be had. */
static char *tb_build_runner_icon(tb_build_session *session, const char *inputs)
{
    const tb_build_project *project = &session->project;
    char *ico = tb_build_join(inputs, "program.ico");
    if (project->icon != NULL)
    {
        char *png = tb_build_join(session->directory, project->icon);
        bool made = tb_build_write_icon(png, ico);
        tb_str_free(NULL, png);
        if (made)
        {
            return ico;
        }
        tb_build_error(session,
                       "project.json:1:1: warning: \"icon\" %s is not a PNG badger can "
                       "read; the program carries badger's icon [icon]\n",
                       project->icon);
    }
    tb_str_free(NULL, ico);
    char *icons = tb_build_join(session->source, "resources\\icons");
    char *fallback = tb_build_join(icons, "badger.ico");
    tb_str_free(NULL, icons);
    return fallback;
}

/* The version resources of the program, and its icon, as a resource
 * script; its path, or NULL when it could not be written. */
static char *tb_build_write_resources(tb_build_session *session)
{
    const tb_build_project *project = &session->project;
    char *inputs = tb_build_join(session->work, "inputs");
    char *icon = tb_build_runner_icon(session, inputs);
    tb_semver version = {0};
    (void)tb_semver_parse(project->version, &version, NULL);
    char *fields[] = {
        tb_build_rc_text(project->publisher),
        tb_build_rc_text(project->description == NULL ? project->name : project->description),
        tb_build_rc_text(project->copyright),
        tb_build_rc_text(project->name),
        tb_build_rc_text(icon),
    };
    char *script =
        tb_fmt_string(NULL,
                      "// Generated by badger build. Do not edit.\n"
                      "#pragma code_page(65001)\n"
                      "#include <winver.h>\n\n"
                      "1 ICON \"%s\"\n\n"
                      "1 VERSIONINFO\n"
                      "FILEVERSION %u,%u,%u,0\n"
                      "PRODUCTVERSION %u,%u,%u,0\n"
                      "FILEFLAGSMASK VS_FFI_FILEFLAGSMASK\n"
                      "FILEFLAGS 0\n"
                      "FILEOS VOS_NT_WINDOWS32\n"
                      "FILETYPE VFT_APP\n"
                      "FILESUBTYPE 0\n"
                      "BEGIN\n"
                      "    BLOCK \"StringFileInfo\"\n"
                      "    BEGIN\n"
                      "        BLOCK \"040904b0\"\n"
                      "        BEGIN\n"
                      "            VALUE \"CompanyName\", \"%s\\0\"\n"
                      "            VALUE \"FileDescription\", \"%s\\0\"\n"
                      "            VALUE \"FileVersion\", \"%s\\0\"\n"
                      "            VALUE \"InternalName\", \"%s\\0\"\n"
                      "            VALUE \"LegalCopyright\", \"%s\\0\"\n"
                      "            VALUE \"OriginalFilename\", \"%s\\0\"\n"
                      "            VALUE \"ProductName\", \"%s\\0\"\n"
                      "            VALUE \"ProductVersion\", \"%s\\0\"\n"
                      "        END\n"
                      "    END\n"
                      "    BLOCK \"VarFileInfo\"\n"
                      "    BEGIN\n"
                      "        VALUE \"Translation\", 0x0409, 1200\n"
                      "    END\n"
                      "END\n",
                      fields[4], (unsigned)(version.major & 0xffff),
                      (unsigned)(version.minor & 0xffff), (unsigned)(version.patch & 0xffff),
                      (unsigned)(version.major & 0xffff), (unsigned)(version.minor & 0xffff),
                      (unsigned)(version.patch & 0xffff), fields[0], fields[1], project->version,
                      project->binary, fields[2], session->program, fields[3], project->version);
    char *path = tb_build_join(inputs, "program.rc");
    if (!tb_build_write_file(path, script, tb_str_length(script)))
    {
        tb_str_free(NULL, path);
        path = NULL;
    }
    tb_str_free(NULL, script);
    for (size_t index = 0; index < sizeof(fields) / sizeof(fields[0]); index++)
    {
        tb_str_free(NULL, fields[index]);
    }
    tb_str_free(NULL, icon);
    tb_str_free(NULL, inputs);
    return path;
}

/* A signing publisher: the manifest's, in the letters the signing script
 * takes. */
static char *tb_build_signing_publisher(const tb_build_project *project)
{
    const char *publisher = project->publisher == NULL ? "badger" : project->publisher;
    char *made = tb_str_dup(NULL, publisher);
    for (size_t index = 0; made[index] != '\0'; index++)
    {
        const char c = made[index];
        const bool kept = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                          (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        if (!kept)
        {
            made[index] = '-';
        }
    }
    return made;
}

/* Whether programs are signed: unless their maker's environment says not to. */
static bool tb_build_signs(void)
{
    const char *const sign = getenv(TB_BUILD_SIGN_VARIABLE);
    return sign == NULL || !tb_str_equal(sign, "0");
}

bool tb_build_host_sign(tb_build_session *session, const char *program)
{
    /* A tool in Ruby is signed as it is linked. */
    if (!session->native || !tb_build_signs())
    {
        return true;
    }
    const char *const thumbprint = getenv(TB_BUILD_THUMBPRINT_VARIABLE);
    const bool chosen = thumbprint != NULL && thumbprint[0] != '\0';
    char *const script =
        tb_build_engine_file(session, TB_BUILD_SIGN_INSTALLED, TB_BUILD_SIGN_SOURCE);
    char *const publisher = tb_build_signing_publisher(&session->project);
    /* A PowerShell 7 above this process leaves a module path that Windows' own
     * PowerShell cannot use. */
    const char *const arguments[] = {"-E",
                                     "env",
                                     "--unset=PSModulePath",
                                     "powershell.exe",
                                     "-NoProfile",
                                     "-NonInteractive",
                                     "-ExecutionPolicy",
                                     "Bypass",
                                     "-File",
                                     script,
                                     "-Action",
                                     "Sign",
                                     "-FilePath",
                                     program,
                                     "-Publisher",
                                     publisher,
                                     "-CertificateThumbprint",
                                     thumbprint};
    const size_t count = sizeof(arguments) / sizeof(arguments[0]) - (chosen ? 0 : 2);
    const bool good = tb_build_run_program(session, "signing the program", session->toolchain.cmake,
                                           arguments, count, NULL);
    tb_str_free(NULL, publisher);
    tb_str_free(NULL, script);
    return good;
}

void tb_build_host_runner_arguments(tb_build_session *session, tb_build_strings *arguments)
{
    char *resources = tb_build_write_resources(session);
    if (resources != NULL)
    {
        tb_build_strings_push_owned(arguments,
                                    tb_fmt_string(NULL, "-DTB_RUNNER_RESOURCE=%s", resources));
        tb_str_free(NULL, resources);
    }
    tb_build_strings_push(arguments, tb_build_signs() ? "-DTB_WINDOWS_SELF_SIGN=ON"
                                                      : "-DTB_WINDOWS_SELF_SIGN=OFF");
    char *publisher = tb_build_signing_publisher(&session->project);
    tb_build_strings_push_owned(arguments, tb_fmt_string(NULL, "-DTB_PUBLISHER=%s", publisher));
    tb_str_free(NULL, publisher);
    const char *thumbprint = getenv(TB_BUILD_THUMBPRINT_VARIABLE);
    tb_build_strings_push_owned(arguments, tb_fmt_string(NULL, "-DTB_WINDOWS_SIGNING_THUMBPRINT=%s",
                                                         thumbprint == NULL ? "" : thumbprint));
}
