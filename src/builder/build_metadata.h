/* What a system's desktop reads of a program: macOS's Info.plist, and Linux's
 * desktop entry and AppStream metadata, written from a manifest. The text is the
 * same whichever system writes it. Private to the builder. */
#ifndef TB_BUILD_METADATA_H
#define TB_BUILD_METADATA_H

#include "build_internal.h"

/* Each returns the file's text, which the caller frees. */
char *tb_build_info_plist(const tb_build_project *project, const char *minimum_os);
char *tb_build_desktop_entry(const tb_build_project *project);
char *tb_build_appstream(const tb_build_project *project);

/* A program's own name in what names it for people. */
const char *tb_build_title(const tb_build_project *project);

#endif
