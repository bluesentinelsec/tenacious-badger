/* Desktop metadata from a manifest (build_metadata.h). */
#include "build_metadata.h"

#include "badger/fmt.h"
#include "badger/str.h"
#include "badger/text.h"
#include "badger/text_builder.h"

#include <stddef.h>

const char *tb_build_title(const tb_build_project *project)
{
    return project->name != NULL ? project->name : project->binary;
}

static const char *tb_build_or(const char *text, const char *otherwise)
{
    return text != NULL ? text : otherwise;
}

/* Text as an XML element or a quoted attribute holds it. The caller frees. */
static char *tb_build_xml(const char *text)
{
    tb_text_builder made = {0};

    tb_text_builder_init(&made, NULL);
    for (size_t index = 0; text[index] != '\0'; index++)
    {
        switch (text[index])
        {
        case '&':
            tb_text_builder_append(&made, TB_TEXT("&amp;"));
            break;
        case '<':
            tb_text_builder_append(&made, TB_TEXT("&lt;"));
            break;
        case '>':
            tb_text_builder_append(&made, TB_TEXT("&gt;"));
            break;
        case '"':
            tb_text_builder_append(&made, TB_TEXT("&quot;"));
            break;
        default:
            tb_text_builder_append_byte(&made, text[index]);
            break;
        }
    }
    return tb_text_builder_finish_cstr(&made, NULL);
}

/* Text as a desktop entry's value holds it, on one line. The caller frees. */
static char *tb_build_entry_value(const char *text)
{
    tb_text_builder made = {0};

    tb_text_builder_init(&made, NULL);
    for (size_t index = 0; text[index] != '\0'; index++)
    {
        const char byte = text[index];
        if (byte == '\\')
        {
            tb_text_builder_append(&made, TB_TEXT("\\\\"));
        }
        else
        {
            tb_text_builder_append_byte(&made, byte == '\n' || byte == '\r' ? ' ' : byte);
        }
    }
    return tb_text_builder_finish_cstr(&made, NULL);
}

char *tb_build_info_plist(const tb_build_project *project, const char *minimum_os)
{
    char *const title = tb_build_xml(tb_build_title(project));
    char *const binary = tb_build_xml(project->binary);
    char *const id =
        tb_build_xml(tb_build_or(project->macos_bundle_id, tb_build_or(project->id, "")));
    char *const version = tb_build_xml(project->version);
    char *const copyright = tb_build_xml(tb_build_or(project->copyright, ""));
    char *const category = tb_build_xml(tb_build_or(project->macos_category, ""));
    char *const text = tb_fmt_string(
        NULL,
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
        "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
        "<plist version=\"1.0\">\n"
        "<dict>\n"
        "    <key>CFBundleName</key><string>%s</string>\n"
        "    <key>CFBundleDisplayName</key><string>%s</string>\n"
        "    <key>CFBundleExecutable</key><string>%s</string>\n"
        "    <key>CFBundleIdentifier</key><string>%s</string>\n"
        "    <key>CFBundlePackageType</key><string>APPL</string>\n"
        "    <key>CFBundleIconFile</key><string>%s.icns</string>\n"
        "    <key>CFBundleShortVersionString</key><string>%s</string>\n"
        "    <key>CFBundleVersion</key><string>%s</string>\n"
        "    <key>CFBundleSupportedPlatforms</key><array><string>MacOSX</string></array>\n"
        "    <key>NSHumanReadableCopyright</key><string>%s</string>\n"
        "    <key>LSMinimumSystemVersion</key><string>%s</string>\n"
        "    <key>LSApplicationCategoryType</key><string>%s</string>\n"
        "    <key>NSHighResolutionCapable</key><true/>\n"
        "</dict>\n"
        "</plist>\n",
        title, title, binary, id, binary, version, version, copyright, minimum_os, category);
    tb_str_free(NULL, category);
    tb_str_free(NULL, copyright);
    tb_str_free(NULL, version);
    tb_str_free(NULL, id);
    tb_str_free(NULL, binary);
    tb_str_free(NULL, title);
    return text;
}

char *tb_build_desktop_entry(const tb_build_project *project)
{
    tb_text_builder categories = {0};
    char *const title = tb_build_entry_value(tb_build_title(project));
    char *const comment = tb_build_entry_value(tb_build_or(project->description, ""));

    tb_text_builder_init(&categories, NULL);
    for (size_t index = 0; index < project->linux_categories.count; index++)
    {
        char *const category = tb_build_entry_value(project->linux_categories.items[index]);
        tb_text_builder_append(&categories, tb_text_from_cstr(category));
        tb_text_builder_append_byte(&categories, ';');
        tb_str_free(NULL, category);
    }
    char *const listed = tb_text_builder_finish_cstr(&categories, NULL);
    char *const text = tb_fmt_string(NULL,
                                     "[Desktop Entry]\n"
                                     "Version=1.0\n"
                                     "Type=Application\n"
                                     "Name=%s\n"
                                     "Comment=%s\n"
                                     "Exec=%s\n"
                                     "Icon=%s\n"
                                     "Terminal=false\n"
                                     "Categories=%s\n",
                                     title, comment, project->binary, project->id, listed);
    tb_str_free(NULL, listed);
    tb_str_free(NULL, comment);
    tb_str_free(NULL, title);
    return text;
}

char *tb_build_appstream(const tb_build_project *project)
{
    const char *const license = tb_build_or(project->license, "proprietary");
    char *const id = tb_build_xml(tb_build_or(project->id, ""));
    char *const title = tb_build_xml(tb_build_title(project));
    char *const publisher = tb_build_xml(tb_build_or(project->publisher, ""));
    char *const description = tb_build_xml(tb_build_or(project->description, ""));
    char *const summary =
        tb_build_xml(tb_build_or(project->linux_summary, tb_build_or(project->description, "")));
    char *const terms =
        tb_build_xml(tb_str_equal(license, "proprietary") ? "LicenseRef-proprietary" : license);
    char *const metadata = tb_build_xml(tb_build_or(project->linux_metadata_license, "CC0-1.0"));
    char *const version = tb_build_xml(project->version);
    char *const address = tb_build_xml(tb_build_or(project->homepage, ""));
    char *const homepage =
        project->homepage == NULL
            ? tb_str_dup(NULL, "")
            : tb_fmt_string(NULL, "  <url type=\"homepage\">%s</url>\n", address);
    char *const text = tb_fmt_string(NULL,
                                     "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                                     "<component type=\"desktop-application\">\n"
                                     "  <id>%s</id>\n"
                                     "  <metadata_license>%s</metadata_license>\n"
                                     "  <project_license>%s</project_license>\n"
                                     "  <name>%s</name>\n"
                                     "  <summary>%s</summary>\n"
                                     "  <developer id=\"%s\"><name>%s</name></developer>\n"
                                     "  <description><p>%s</p></description>\n"
                                     "  <launchable type=\"desktop-id\">%s.desktop</launchable>\n"
                                     "%s"
                                     "  <releases><release version=\"%s\"/></releases>\n"
                                     "  <content_rating type=\"oars-1.1\"/>\n"
                                     "</component>\n",
                                     id, metadata, terms, title, summary, id, publisher,
                                     description, id, homepage, version);
    tb_str_free(NULL, homepage);
    tb_str_free(NULL, address);
    tb_str_free(NULL, version);
    tb_str_free(NULL, metadata);
    tb_str_free(NULL, terms);
    tb_str_free(NULL, summary);
    tb_str_free(NULL, description);
    tb_str_free(NULL, publisher);
    tb_str_free(NULL, title);
    tb_str_free(NULL, id);
    return text;
}
