/* Writing C for the software renderer from the compiler's own form.
 *
 * The C runs a shader for four lanes at once, a quad of two by two pixels or
 * four vertices, each value a `tb_lanes` of the renderer's
 * (src/rhi/software/soft_lanes.h). A vector is written as its components, a
 * struct as its members, and a function where it is called, so what is left is
 * arithmetic on lanes, which any C compiler keeps in registers.
 *
 * Lanes that part at a branch run both sides, one after the other, and what
 * each side stores is kept for its own lanes alone. A branch on what is the same
 * for a whole draw runs one side, and what is computed from constants alone is
 * computed once for all the quads of a call. */
#ifndef TB_SHADER_C_H
#define TB_SHADER_C_H

#include "shader_form.h"

#include "badger/shader.h"

/* Write the one entry point of `form`, a vertex or a pixel shader, as C, in
 * `arena`. Returns false, with why and where in the sources, when the shader
 * uses what the writer does not write. */
bool tb_shader_write_c(const tb_shader_form *form, const tb_shader_reflection *reflection,
                       tb_arena *arena, const char **source, size_t *size,
                       tb_shader_location *location, const char **reason);

#endif
