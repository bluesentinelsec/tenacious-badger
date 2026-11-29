/* A structural check of the SPIR-V modules the shader compiler writes, for
 * tests: the invariants of the specification that the writer relies on and
 * that a driver would reject a module for breaking. It is no full validator:
 * it checks the module's layout, its ids, its functions' blocks and
 * structured merges, the interface of its entry point, and the decorations
 * Vulkan requires of its variables. */
#ifndef TB_TEST_SPIRV_CHECK_H
#define TB_TEST_SPIRV_CHECK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Check a module of `size` bytes. Returns true when it keeps every rule
 * checked; otherwise false, with why in `why` (of `capacity` bytes). */
bool tb_spirv_check(const void *code, size_t size, char *why, size_t capacity);

/* Whether a module declares a capability. */
bool tb_spirv_has_capability(const void *code, size_t size, uint32_t capability);

/* Whether a module has an instruction of an opcode whose operands start
 * with `operands` (`count` of them, after its first word). */
bool tb_spirv_has_instruction(const void *code, size_t size, uint32_t opcode,
                              const uint32_t *operands, size_t count);

/* The location of the stage variable named `text`, or UINT32_MAX for none. */
uint32_t tb_spirv_location_of(const void *code, size_t size, const char *text);

#endif
