/* Whether a file of Windows carries a valid signature of a publisher's, asked
 * before a library that is not the system's is loaded. */
#ifndef TB_STREAMLINE_TRUST_H
#define TB_STREAMLINE_TRUST_H

#include <stdbool.h>
#include <wchar.h>

/* Whether the file at an absolute path has an Authenticode signature that
 * Windows trusts, whose certificate names `publisher`. Whether it was revoked
 * since is not asked of the network. False, too, where Windows' libraries
 * that say so cannot be loaded. */
bool tb_streamline_signed_by(const wchar_t *path, const wchar_t *publisher);

#endif
