/* The OpenGL backend's submissions: a list's commands made calls of OpenGL's,
 * on the one context, under the device's lock. What a call would set to what
 * it is already is left out, since a driver checks each at some cost, and
 * nothing here waits for the GPU. */
#include "badger/assert.h"
#include "badger/log.h"
#include "badger/memory.h"
#include "gl_internal.h"
#include <string.h>

/* The texture units the engine's shaders and a caller's bind, for both stages. */
#define UNITS 64u
/* How long one wait holds the context, in nanoseconds: others use it between. */
#define WAIT_NANOSECONDS 1000000u

typedef struct bound_unit
{
    gl_view view;
    GLuint sampler;
    bool known;
} bound_unit;

/* What the context has bound, since something else than a draw last changed it. */
typedef struct bound_state
{
    gl_pipeline *pipeline; /* NULL for nothing known */
    bool pushed;
    uint32_t push;
    gl_range constants[TB_RHI_CONSTANT_BUFFER_SLOTS];
    gl_range vertices[TB_RHI_VERTEX_BUFFERS];
    bool vertices_set;
    uint32_t first_instance; /* the vertex pointers are of */
    bound_unit units[UNITS];
} bound_state;

typedef struct replay
{
    gl_device *device;
    const gl_list *list;
    size_t first_push; /* the list's first block among the submission's */
    uint64_t submission;
    bound_state bound;
} replay;

/* ---------------------------------------------------------------------------
 * What a pass draws to.
 * ------------------------------------------------------------------------- */

void tb_gl_forget_target(gl_device *d, const gl_texture *texture)
{
    size_t kept = 0;
    for (size_t i = 0; i < d->target_count; i++)
    {
        const gl_target target = d->targets[i];
        bool part = false;
        for (uint32_t k = 0; k <= TB_RHI_COLOR_TARGETS; k++)
        {
            part = part || target.key.textures[k] == texture;
        }
        if (part)
        {
            d->api.DeleteFramebuffers(1, &target.framebuffer);
            continue;
        }
        d->targets[kept] = target;
        kept++;
    }
    d->target_count = kept;
}

static bool same_target(const gl_target_key *left, const gl_target_key *right)
{
    for (uint32_t i = 0; i <= TB_RHI_COLOR_TARGETS; i++)
    {
        if (left->textures[i] != right->textures[i] ||
            (i < TB_RHI_COLOR_TARGETS &&
             (left->mips[i] != right->mips[i] || left->layers[i] != right->layers[i])))
        {
            return false;
        }
    }
    return true;
}

/* Bind the framebuffer of a pass's textures, made the first time. */
static void bind_target(gl_device *d, const tb_rhi_pass_ref *pass)
{
    gl_api *const g = &d->api;
    const gl_texture *const depth = (const gl_texture *)pass->depth_texture.object;
    gl_target made = TB_ZERO;
    GLenum colors[TB_RHI_COLOR_TARGETS] = {0};
    for (uint32_t i = 0; i < pass->color_count; i++)
    {
        made.key.textures[i] = (const gl_texture *)pass->color_textures[i].object;
        made.key.mips[i] = pass->colors[i].mip;
        made.key.layers[i] = pass->colors[i].layer;
    }
    made.key.textures[TB_RHI_COLOR_TARGETS] = depth;
    for (size_t i = 0; i < d->target_count; i++)
    {
        if (same_target(&d->targets[i].key, &made.key))
        {
            g->BindFramebuffer(GL_FRAMEBUFFER, d->targets[i].framebuffer);
            return;
        }
    }
    g->GenFramebuffers(1, &made.framebuffer);
    g->BindFramebuffer(GL_FRAMEBUFFER, made.framebuffer);
    for (uint32_t i = 0; i < pass->color_count; i++)
    {
        colors[i] = GL_COLOR_ATTACHMENT0 + i;
        tb_gl_attach_image(d, GL_FRAMEBUFFER, colors[i], made.key.textures[i], made.key.mips[i],
                           made.key.layers[i]);
    }
    g->DrawBuffers((GLsizei)pass->color_count, colors);
    g->ReadBuffer(pass->color_count ? GL_COLOR_ATTACHMENT0 : GL_NONE);
    if (depth)
    {
        tb_gl_attach_image(d, GL_FRAMEBUFFER,
                           depth->desc.format == TB_RHI_FORMAT_D24_UNORM_S8_UINT
                               ? GL_DEPTH_STENCIL_ATTACHMENT
                               : GL_DEPTH_ATTACHMENT,
                           depth, 0, 0);
    }
    if (d->target_count == d->target_capacity)
    {
        d->target_capacity = d->target_capacity == 0 ? 64 : d->target_capacity * 2;
        d->targets =
            (gl_target *)tb_realloc_array(d->targets, d->target_capacity, sizeof(*d->targets));
    }
    d->targets[d->target_count] = made;
    d->target_count++;
}

static void begin_pass(gl_device *d, const tb_rhi_pass_ref *pass)
{
    gl_api *const g = &d->api;
    const gl_texture *const depth = (const gl_texture *)pass->depth_texture.object;
    bind_target(d, pass);
    g->Viewport(0, 0, (GLsizei)pass->width, (GLsizei)pass->height);
    g->DepthRange(0, 1);
    g->Enable(GL_SCISSOR_TEST);
    g->Scissor(0, 0, (GLsizei)pass->width, (GLsizei)pass->height);
    for (uint32_t i = 0; i < pass->color_count; i++)
    {
        if (pass->colors[i].load == TB_RHI_LOAD_CLEAR)
        {
            g->ColorMaski(i, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            g->ClearBufferfv(GL_COLOR, (GLint)i, pass->colors[i].clear);
        }
    }
    if (depth && pass->depth.load == TB_RHI_LOAD_CLEAR)
    {
        g->DepthMask(GL_TRUE);
        if (depth->desc.format == TB_RHI_FORMAT_D24_UNORM_S8_UINT)
        {
            g->ClearBufferfi(GL_DEPTH_STENCIL, 0, pass->depth.clear, pass->depth.stencil_clear);
        }
        else
        {
            g->ClearBufferfv(GL_DEPTH, 0, &pass->depth.clear);
        }
    }
}

/* ---------------------------------------------------------------------------
 * A draw's bindings.
 * ------------------------------------------------------------------------- */

static const uint8_t *draw_push(const replay *r, const gl_draw_state *s)
{
    return TB_ARRAY_AT(r->list->pushes, gl_push, s->push)->bytes;
}

/* The heap index a binding names, read from the draw's constants. */
static uint32_t draw_index(const replay *r, const gl_draw_state *s, const gl_binding *binding)
{
    uint32_t index = TB_RHI_NO_INDEX;
    const uint8_t *bytes = NULL;
    uint64_t available = 0;
    if (!binding->buffer)
    {
        bytes = draw_push(r, s);
        available = TB_RHI_PUSH_CONSTANT_BYTES;
    }
    else
    {
        const gl_range range = s->constants[binding->buffer - 1];
        if (range.buffer && range.buffer->cpu && range.offset <= range.buffer->size)
        {
            bytes = range.buffer->cpu + range.offset;
            available = range.buffer->size - range.offset;
        }
    }
    if (bytes && (uint64_t)binding->offset + sizeof(index) <= available)
    {
        memcpy(&index, bytes + binding->offset, sizeof(index));
    }
    return index;
}

static bool same_range(gl_range left, gl_range right)
{
    return left.buffer == right.buffer && left.offset == right.offset;
}

static void set_constants(replay *r, const gl_draw_state *s)
{
    gl_device *const d = r->device;
    if (!r->bound.pushed || r->bound.push != s->push)
    {
        d->api.BindBufferRange(GL_UNIFORM_BUFFER, 0, d->push,
                               (GLintptr)((r->first_push + s->push) * d->push_stride),
                               TB_RHI_PUSH_CONSTANT_BYTES);
        r->bound.pushed = true;
        r->bound.push = s->push;
    }
    for (unsigned i = 0; i < TB_RHI_CONSTANT_BUFFER_SLOTS; i++)
    {
        const gl_range range = s->constants[i];
        if (range.buffer && !same_range(range, r->bound.constants[i]))
        {
            d->api.BindBufferRange(GL_UNIFORM_BUFFER, i + 1, range.buffer->name,
                                   (GLintptr)range.offset,
                                   (GLsizeiptr)(range.buffer->size - range.offset));
            r->bound.constants[i] = range;
        }
    }
}

static void set_unit(replay *r, GLuint at, gl_view view, GLuint sampler)
{
    gl_api *const g = &r->device->api;
    TB_ASSERT(at < UNITS);
    bound_unit *const unit = &r->bound.units[at];
    if (!unit->known || unit->view.name != view.name || unit->view.target != view.target)
    {
        g->ActiveTexture(GL_TEXTURE0 + at);
        g->BindTexture(view.target, view.name);
    }
    if (!unit->known || unit->sampler != sampler)
    {
        g->BindSampler(at, sampler);
    }
    *unit = TB_LITERAL(bound_unit){view, sampler, true};
}

static void set_resources(replay *r, const gl_draw_state *s)
{
    const gl_device *const d = r->device;
    for (unsigned k = 0; k < 2; k++)
    {
        const gl_stage *const stage = &s->pipeline->stages[k];
        GLuint sampler = 0;
        for (uint32_t j = 0; j < stage->count; j++)
        {
            if (stage->bindings[j].heap == 6)
            {
                const uint32_t index = draw_index(r, s, &stage->bindings[j]);
                sampler = index < d->sampler_count ? d->samplers[index] : 0;
            }
        }
        for (uint32_t j = 0; j < stage->count; j++)
        {
            const gl_binding *const b = &stage->bindings[j];
            if (b->unit < 0)
            {
                continue;
            }
            const uint32_t index = draw_index(r, s, b);
            const GLenum target = b->heap == 0   ? GL_TEXTURE_BUFFER
                                  : b->heap == 3 ? GL_TEXTURE_CUBE_MAP
                                                 : GL_TEXTURE_2D;
            gl_view view = index < d->view_count ? d->views[index] : TB_LITERAL(gl_view){0};
            if (view.target != target)
            {
                view =
                    TB_LITERAL(gl_view){target == GL_TEXTURE_CUBE_MAP ? d->empty_cube : 0, target};
            }
            set_unit(r, (GLuint)b->unit, view, b->heap == 0 ? 0 : sampler);
        }
    }
}

static void set_pipeline(gl_device *d, const gl_pipeline *p)
{
    gl_api *const g = &d->api;
    const tb_rhi_graphics_pipeline_desc *const desc = &p->desc;
    g->UseProgram(p->name);
    if (desc->depth_test)
    {
        g->Enable(GL_DEPTH_TEST);
    }
    else
    {
        g->Disable(GL_DEPTH_TEST);
    }
    g->DepthFunc(GL_NEVER + (GLenum)desc->depth_compare);
    g->DepthMask(desc->depth_write);
    if (desc->cull == TB_RHI_CULL_NONE)
    {
        g->Disable(GL_CULL_FACE);
    }
    else
    {
        g->Enable(GL_CULL_FACE);
        g->CullFace(desc->cull == TB_RHI_CULL_BACK ? GL_BACK : GL_FRONT);
    }
    g->FrontFace(desc->clockwise_front ? GL_CCW : GL_CW);
    g->PolygonMode(GL_FRONT_AND_BACK, desc->wireframe ? GL_LINE : GL_FILL);
    if (desc->depth_bias != 0.0f || desc->depth_bias_slope != 0.0f)
    {
        g->Enable(GL_POLYGON_OFFSET_FILL);
        g->PolygonOffset(desc->depth_bias_slope, desc->depth_bias);
    }
    else
    {
        g->Disable(GL_POLYGON_OFFSET_FILL);
    }
    static const GLenum ops[] = {GL_FUNC_ADD, GL_FUNC_SUBTRACT, GL_FUNC_REVERSE_SUBTRACT, GL_MIN,
                                 GL_MAX};
    static const GLenum factors[] = {GL_ZERO,      GL_ONE,
                                     GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR,
                                     GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA,
                                     GL_DST_COLOR, GL_ONE_MINUS_DST_COLOR,
                                     GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA};
    for (uint32_t i = 0; i < desc->color_count; i++)
    {
        const tb_rhi_blend *const b = &desc->blend[i];
        if (b->enabled)
        {
            g->Enablei(GL_BLEND, i);
            g->BlendFuncSeparatei(i, factors[b->color_source], factors[b->color_dest],
                                  factors[b->alpha_source], factors[b->alpha_dest]);
            g->BlendEquationSeparatei(i, ops[b->color_op], ops[b->alpha_op]);
        }
        else
        {
            g->Disablei(GL_BLEND, i);
        }
        g->ColorMaski(i, !(b->write_mask_off & 1), !(b->write_mask_off & 2),
                      !(b->write_mask_off & 4), !(b->write_mask_off & 8));
    }
}

static bool same_vertices(const replay *r, const gl_draw *draw)
{
    const gl_pipeline *const p = draw->state.pipeline;
    if (!r->bound.vertices_set || r->bound.first_instance != draw->first_instance)
    {
        return false;
    }
    for (uint32_t i = 0; i < p->desc.attribute_count; i++)
    {
        const uint32_t slot = p->attributes[i].buffer;
        if (!same_range(r->bound.vertices[slot], draw->state.vertices[slot]))
        {
            return false;
        }
    }
    return true;
}

/* Point a pipeline's vertex attributes at the draw's buffers, and turn off
 * those another left on. */
static void set_vertices(replay *r, const gl_draw *draw)
{
    gl_device *const d = r->device;
    gl_api *const g = &d->api;
    const gl_pipeline *const p = draw->state.pipeline;
    uint32_t enabled = 0;
    if (same_vertices(r, draw))
    {
        return;
    }
    for (uint32_t i = 0; i < p->desc.attribute_count; i++)
    {
        if (p->locations[i] < 0)
        {
            continue;
        }
        const GLuint location = (GLuint)p->locations[i];
        const tb_rhi_vertex_attribute *const a = &p->attributes[i];
        const gl_range range = draw->state.vertices[a->buffer];
        const tb_rhi_vertex_buffer_layout layout = p->desc.buffers[a->buffer];
        const gl_format fmt = tb_gl_format(a->format);
        const uintptr_t offset =
            (uintptr_t)range.offset + a->offset +
            (layout.step == TB_RHI_STEP_INSTANCE ? (uintptr_t)draw->first_instance * layout.stride
                                                 : 0);
        g->BindBuffer(GL_ARRAY_BUFFER, range.buffer->name);
        if ((d->enabled & (1u << location)) == 0)
        {
            g->EnableVertexAttribArray(location);
        }
        enabled |= 1u << location;
        if (fmt.channels == GL_RED_INTEGER)
        {
            g->VertexAttribIPointer(location, fmt.count, fmt.type, (GLsizei)layout.stride,
                                    (const void *)offset);
        }
        else
        {
            g->VertexAttribPointer(location, fmt.count, fmt.type, fmt.type == GL_UNSIGNED_BYTE,
                                   (GLsizei)layout.stride, (const void *)offset);
        }
        g->VertexAttribDivisor(location, layout.step == TB_RHI_STEP_INSTANCE ? 1u : 0u);
    }
    for (uint32_t location = 0; location < 32; location++)
    {
        if ((d->enabled & ~enabled & (1u << location)) != 0)
        {
            g->DisableVertexAttribArray(location);
        }
    }
    d->enabled = enabled;
    memcpy(r->bound.vertices, draw->state.vertices, sizeof(r->bound.vertices));
    r->bound.first_instance = draw->first_instance;
    r->bound.vertices_set = true;
}

static void draw_geometry(replay *r, const gl_draw *draw)
{
    static const GLenum modes[] = {GL_TRIANGLES, GL_TRIANGLE_STRIP, GL_LINES, GL_LINE_STRIP,
                                   GL_POINTS};
    gl_pipeline *const p = draw->state.pipeline;
    gl_api *const g = &r->device->api;
    const GLenum mode = modes[p->desc.topology];
    if (r->bound.pipeline != p)
    {
        set_pipeline(r->device, p);
        r->bound.pipeline = p;
        r->bound.vertices_set = false;
    }
    if (p->first_instance >= 0 && p->first_instance_set != draw->first_instance)
    {
        g->Uniform1ui(p->first_instance, draw->first_instance);
        p->first_instance_set = draw->first_instance;
    }
    set_constants(r, &draw->state);
    set_resources(r, &draw->state);
    set_vertices(r, draw);
    if (draw->indexed)
    {
        const bool wide = draw->state.index_format == TB_RHI_FORMAT_R32_UINT;
        const uintptr_t offset =
            (uintptr_t)draw->state.indices.offset + (uintptr_t)draw->first * (wide ? 4u : 2u);
        g->BindBuffer(GL_ELEMENT_ARRAY_BUFFER, draw->state.indices.buffer->name);
        g->DrawElementsInstancedBaseVertex(
            mode, (GLsizei)draw->count, wide ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT,
            (const void *)offset, (GLsizei)draw->instances, draw->base);
        return;
    }
    g->DrawArraysInstanced(mode, (GLint)draw->first, (GLsizei)draw->count,
                           (GLsizei)draw->instances);
}

/* ---------------------------------------------------------------------------
 * Copies of textures.
 * ------------------------------------------------------------------------- */

/* Rows of texels, or of blocks, that lie together. */
static void upload_rows(gl_api *g, const tb_rhi_texture_copy_ref *copy, uint32_t first,
                        uint32_t rows, const void *pixels)
{
    const gl_texture *const t = (const gl_texture *)copy->texture.object;
    const gl_format fmt = tb_gl_format(t->desc.format);
    const uint32_t side = tb_rhi_format_block_side(t->desc.format);
    const GLint y = copy->region.y + (GLint)(first * side);
    const GLenum image = t->view.target == GL_TEXTURE_CUBE_MAP
                             ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + copy->layer
                             : GL_TEXTURE_2D;
    if (side > 1)
    {
        const uint32_t left = copy->region.height - first * side;
        const uint32_t height = rows * side < left ? rows * side : left;
        g->CompressedTexSubImage2D(image, (GLint)copy->mip, copy->region.x, y,
                                   (GLsizei)copy->region.width, (GLsizei)height,
                                   (GLenum)fmt.internal,
                                   (GLsizei)((copy->region.width + side - 1u) / side * rows *
                                             tb_rhi_format_size(t->desc.format)),
                                   pixels);
        return;
    }
    if (t->view.target == GL_TEXTURE_2D_ARRAY)
    {
        g->TexSubImage3D(t->view.target, (GLint)copy->mip, copy->region.x, y, (GLint)copy->layer,
                         (GLsizei)copy->region.width, (GLsizei)rows, 1, fmt.channels, fmt.type,
                         pixels);
        return;
    }
    g->TexSubImage2D(image, (GLint)copy->mip, copy->region.x, y, (GLsizei)copy->region.width,
                     (GLsizei)rows, fmt.channels, fmt.type, pixels);
}

/* Fill a region of a texture. A buffer's rows may be farther apart than they
 * are long, which Apple's driver can miss in a buffer of its own: from the CPU's
 * memory they are packed, and from the GPU's copied one by one. */
static void upload_image(gl_device *d, const tb_rhi_texture_copy_ref *copy)
{
    gl_api *const g = &d->api;
    const gl_texture *const t = (const gl_texture *)copy->texture.object;
    const gl_buffer *const b = (const gl_buffer *)copy->buffer;
    const uint32_t side = tb_rhi_format_block_side(t->desc.format);
    const uint32_t rows = (copy->region.height + side - 1u) / side;
    const size_t row =
        (size_t)((copy->region.width + side - 1u) / side) * tb_rhi_format_size(t->desc.format);
    g->BindTexture(t->view.target, t->view.name);
    g->PixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (b->cpu == NULL)
    {
        g->BindBuffer(GL_PIXEL_UNPACK_BUFFER, b->name);
        for (uint32_t y = 0; y < rows; y++)
        {
            upload_rows(g, copy, y, 1,
                        (const void *)(uintptr_t)(copy->offset + (uint64_t)y * copy->row_pitch));
        }
        g->BindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        return;
    }
    g->BindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    const uint8_t *const bytes = b->cpu + copy->offset;
    if (copy->row_pitch == row)
    {
        upload_rows(g, copy, 0, rows, bytes);
        return;
    }
    uint8_t *const packed = (uint8_t *)tb_calloc(rows, row);
    for (uint32_t y = 0; y < rows; y++)
    {
        memcpy(packed + y * row, bytes + (size_t)y * copy->row_pitch, row);
    }
    upload_rows(g, copy, 0, rows, packed);
    tb_free(packed);
}

/* Copy a region of a texture to a buffer, row by row for the same reason; the
 * bytes between rows are left as they were. */
static void read_image(gl_device *d, const tb_rhi_texture_copy_ref *copy)
{
    gl_api *const g = &d->api;
    const gl_texture *const t = (const gl_texture *)copy->texture.object;
    const gl_buffer *const b = (const gl_buffer *)copy->buffer;
    const gl_format fmt = tb_gl_format(t->desc.format);
    const bool depth = tb_rhi_format_is_depth(t->desc.format);
    const GLenum attachment = t->desc.format == TB_RHI_FORMAT_D24_UNORM_S8_UINT
                                  ? GL_DEPTH_STENCIL_ATTACHMENT
                              : depth ? GL_DEPTH_ATTACHMENT
                                      : GL_COLOR_ATTACHMENT0;
    GLuint framebuffer = 0;
    g->GenFramebuffers(1, &framebuffer);
    g->BindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
    tb_gl_attach_image(d, GL_READ_FRAMEBUFFER, attachment, t, copy->mip, copy->layer);
    g->ReadBuffer(depth ? GL_NONE : GL_COLOR_ATTACHMENT0);
    g->BindBuffer(GL_PIXEL_PACK_BUFFER, b->name);
    g->PixelStorei(GL_PACK_ALIGNMENT, 1);
    for (uint32_t y = 0; y < copy->region.height; y++)
    {
        g->ReadPixels(copy->region.x, copy->region.y + (GLint)y, (GLsizei)copy->region.width, 1,
                      fmt.channels, fmt.type,
                      (void *)(uintptr_t)(copy->offset + (uint64_t)y * copy->row_pitch));
    }
    if (b->cpu != NULL)
    {
        g->GetBufferSubData(GL_PIXEL_PACK_BUFFER, 0, (GLsizeiptr)b->size, b->cpu);
    }
    g->BindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    g->DeleteFramebuffers(1, &framebuffer);
}

/* ---------------------------------------------------------------------------
 * A submission.
 * ------------------------------------------------------------------------- */

static void execute(replay *r, const gl_command *cmd)
{
    gl_device *const d = r->device;
    gl_api *const g = &d->api;
    switch (cmd->operation)
    {
    case GL_BEGIN_PASS:
        begin_pass(d, &cmd->data.pass);
        r->bound = TB_LITERAL(bound_state){0};
        break;
    case GL_END_PASS:
        break;
    case GL_VIEWPORT_OP: {
        const float *const v = cmd->data.viewport;
        g->Viewport((GLint)v[0], (GLint)v[1], (GLsizei)v[2], (GLsizei)v[3]);
        g->DepthRange((double)v[4], (double)v[5]);
        break;
    }
    case GL_SCISSOR_OP: {
        const tb_rhi_rect rect = cmd->data.scissor;
        g->Scissor(rect.x, rect.y, (GLsizei)rect.width, (GLsizei)rect.height);
        break;
    }
    case GL_DRAW_OP:
        draw_geometry(r, &cmd->data.draw);
        break;
    case GL_COPY_BUFFER_OP:
        tb_gl_copy_buffer(d, &cmd->data.copy);
        break;
    case GL_UPLOAD_OP:
        upload_image(d, &cmd->data.image);
        r->bound = TB_LITERAL(bound_state){0};
        break;
    case GL_READ_OP:
        read_image(d, &cmd->data.image);
        break;
    case GL_STAMP_OP:
        tb_gl_stamp(d, cmd->data.stamp.buffer, cmd->data.stamp.offset, r->submission);
        break;
    }
}

uint32_t tb_gl_push_stride(uint32_t alignment)
{
    const uint32_t least = TB_RHI_PUSH_CONSTANT_BYTES;
    return alignment <= 1 ? least : (least + alignment - 1) / alignment * alignment;
}

/* Fill the buffer of push constants with every draw's of a submission, in
 * memory of its own: the last's may still be read. */
static void upload_pushes(gl_device *d, void *const *lists, size_t count)
{
    size_t blocks = 0;
    for (size_t i = 0; i < count; i++)
    {
        blocks += tb_array_length(((const gl_list *)lists[i])->pushes);
    }
    const size_t bytes = blocks * d->push_stride;
    if (bytes == 0)
    {
        return;
    }
    if (bytes > d->push_capacity)
    {
        tb_free(d->pushes);
        d->push_capacity = bytes * 2;
        d->pushes = (uint8_t *)tb_calloc(d->push_capacity, 1);
    }
    uint8_t *at = d->pushes;
    for (size_t i = 0; i < count; i++)
    {
        const tb_array *const pushes = ((const gl_list *)lists[i])->pushes;
        for (size_t j = 0; j < tb_array_length(pushes); j++)
        {
            memcpy(at, TB_ARRAY_AT(pushes, gl_push, j)->bytes, TB_RHI_PUSH_CONSTANT_BYTES);
            at += d->push_stride;
        }
    }
    d->api.BindBuffer(GL_UNIFORM_BUFFER, d->push);
    d->api.BufferData(GL_UNIFORM_BUFFER, (GLsizeiptr)bytes, d->pushes, GL_STREAM_DRAW);
}

/* Whether the driver refused something since it was last asked, which loses
 * the device. */
static void check(gl_device *d, const char *what, unsigned number)
{
    const GLenum status = d->api.GetError();
    if (status == GL_NO_ERROR)
    {
        return;
    }
    if (d->log)
    {
        (void)tb_log_error(d->log, "OpenGL %s %u returned 0x%x", what, number, status);
    }
    d->lost = true;
}

static void replay_list(replay *r)
{
    const tb_array *const commands = r->list->commands;
    for (size_t j = 0; j < tb_array_length(commands); j++)
    {
        const gl_command *const cmd = TB_ARRAY_AT(commands, gl_command, j);
        execute(r, cmd);
        if (r->device->validation)
        {
            check(r->device, "command", (unsigned)cmd->operation);
        }
    }
}

tb_rhi_result tb_gl_submit(void *state, void *const *lists, size_t count, uint64_t submission)
{
    gl_device *const d = (gl_device *)state;
    size_t first_push = 0;
    tb_gl_enter(d);
    tb_gl_flush_uploads(d);
    upload_pushes(d, lists, count);
    for (size_t i = 0; i < count; i++)
    {
        gl_list *const list = (gl_list *)lists[i];
        replay r = {.device = d, .list = list, .first_push = first_push, .submission = submission};
        replay_list(&r);
        first_push += tb_array_length(list->pushes);
        tb_gl_list_discard(d, list);
    }
    if (d->pending_count == d->pending_capacity)
    {
        d->pending_capacity = d->pending_capacity == 0 ? 8 : d->pending_capacity * 2;
        d->pending =
            (gl_pending *)tb_realloc_array(d->pending, d->pending_capacity, sizeof(*d->pending));
    }
    d->pending[d->pending_count] =
        TB_LITERAL(gl_pending){d->api.FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0), submission};
    d->pending_count++;
    d->api.Flush();
    check(d, "submission", (unsigned)submission);
    const tb_rhi_result result = d->lost ? TB_RHI_DEVICE_LOST : TB_RHI_OK;
    tb_gl_leave(d);
    return result;
}

/* Learn which submissions the GPU has finished, giving the oldest a time to. */
static void poll(gl_device *d, GLuint64 nanoseconds)
{
    size_t done = 0;
    while (done < d->pending_count)
    {
        const gl_pending pending = d->pending[done];
        const GLenum status = d->api.ClientWaitSync(pending.fence, 0, done == 0 ? nanoseconds : 0u);
        if (status == GL_WAIT_FAILED)
        {
            /* coverage-off: a fence of this context is waited for unless the driver fails */
            d->lost = true;
            break;
            /* coverage-on */
        }
        if (status != GL_ALREADY_SIGNALED && status != GL_CONDITION_SATISFIED)
        {
            break;
        }
        d->api.DeleteSync(pending.fence);
        d->completed = pending.submission;
        done++;
    }
    d->pending_count -= done;
    memmove(d->pending, d->pending + done, d->pending_count * sizeof(*d->pending));
}

/* The last submission finished, once the oldest has been given a time to. */
static uint64_t progress(gl_device *d, GLuint64 nanoseconds)
{
    tb_gl_enter(d);
    if (d->pending_count > 0)
    {
        poll(d, nanoseconds);
    }
    const uint64_t completed = d->completed;
    tb_gl_leave(d);
    return completed;
}

uint64_t tb_gl_completed(void *state)
{
    gl_device *const d = (gl_device *)state;
    tb_mutex_lock(&d->lock);
    const bool idle = d->pending_count == 0;
    const uint64_t completed = d->completed;
    tb_mutex_unlock(&d->lock);
    return idle ? completed : progress(d, 0);
}

tb_rhi_result tb_gl_wait(void *state, uint64_t submission)
{
    gl_device *const d = (gl_device *)state;
    bool waiting = true;
    bool lost = false;
    while (waiting)
    {
        const bool done = progress(d, WAIT_NANOSECONDS) >= submission;
        tb_mutex_lock(&d->lock);
        lost = d->lost;
        tb_mutex_unlock(&d->lock);
        waiting = !done && !lost;
    }
    return lost ? TB_RHI_DEVICE_LOST : TB_RHI_OK;
}

void tb_gl_release_replay(gl_device *d)
{
    tb_free(d->pushes);
    tb_free(d->pending);
    tb_free(d->targets);
}
