#include "badger/assert.h"
#include "badger/fmt.h"
#include "badger/log.h"
#include "badger/memory.h"
#include "badger/str.h"
#include "badger/window.h"
#include "gl_internal.h"
#include <limits.h>
#include <string.h>

/* The device serializes its native context, including resource maintenance
 * from worker threads. Command recording itself requires no GL context. */
void tb_gl_enter(gl_device *d)
{
    tb_mutex_lock(&d->lock);
    const tb_rhi_result entered = tb_gl_context_enter(d->context, &d->previous, NULL);
    TB_ASSERT_MSG(entered == TB_RHI_OK, "could not enter the OpenGL device context");
}
void tb_gl_leave(gl_device *d)
{
    const tb_rhi_result left = tb_gl_context_leave(d->context, &d->previous, NULL);
    TB_ASSERT_MSG(left == TB_RHI_OK, "could not restore the previous OpenGL context");
    tb_mutex_unlock(&d->lock);
}
static tb_rhi_result load_api(gl_device *d, tb_rhi_error *error)
{
    enum
    {
#define TB_GL_PROC(returns, name, args) GL_ENTRY_##name,
#include "gl_functions.inc"
#undef TB_GL_PROC
        GL_ENTRIES
    };
    tb_library_function addresses[GL_ENTRIES] = {0};
    const tb_library_binding bindings[] = {
#define TB_GL_PROC(returns, name, args) {"gl" #name, &addresses[GL_ENTRY_##name], true},
#include "gl_functions.inc"
#undef TB_GL_PROC
    };
    const tb_rhi_result result = tb_gl_context_bind(d->context, bindings, GL_ENTRIES, error);
    if (result == TB_RHI_OK)
    {
#define TB_GL_PROC(returns, name, args)                                                            \
    d->api.name = (returns(TB_GL_CALL *) args)addresses[GL_ENTRY_##name];
#include "gl_functions.inc"
#undef TB_GL_PROC
    }
    return result;
}

/* The driver's GL_KHR_debug messages, as the Direct3D backends write their
 * debug layers': misuse and undefined behavior as errors, other serious
 * reports as warnings, and the rest for diagnosis. Performance notes are
 * information: a vendor driver reports where it moves memory as it learns
 * how a buffer is used, which is not misuse. */
static void TB_GL_CALL debug_message(GLenum source, GLenum type, GLuint id, GLenum severity,
                                     GLsizei length, const GLchar *message, const void *state)
{
    (void)source;
    const gl_device *const d = state;
    tb_log_level level = TB_LOG_DEBUG;
    if (type == GL_DEBUG_TYPE_ERROR || type == GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR)
    {
        level = TB_LOG_ERROR;
    }
    else if (type == GL_DEBUG_TYPE_PERFORMANCE)
    {
        level = TB_LOG_INFO;
    }
    else if (severity == GL_DEBUG_SEVERITY_HIGH || severity == GL_DEBUG_SEVERITY_MEDIUM)
    {
        level = TB_LOG_WARNING;
    }
    else if (severity == GL_DEBUG_SEVERITY_LOW)
    {
        level = TB_LOG_INFO;
    }
    (void)tb_log_log(d->log, level, "opengl: %.*s (%u)", length > 0 ? (int)length : 0, message, id);
}

/* Under validation, write what the driver reports through GL_KHR_debug, on
 * the thread that makes each call. A driver without it reports nothing. */
static void enable_debug_output(gl_device *d)
{
    typedef void(TB_GL_CALL * debug_callback)(GLenum, GLenum, GLuint, GLenum, GLsizei,
                                              const GLchar *, const void *);
    void(TB_GL_CALL * set_callback)(debug_callback, const void *) = NULL;
    const tb_library_binding binding = {"glDebugMessageCallback",
                                        (tb_library_function *)&set_callback, false};
    if (d->log == NULL || tb_gl_context_bind(d->context, &binding, 1, NULL) != TB_RHI_OK ||
        set_callback == NULL)
    {
        return;
    }
    d->api.Enable(GL_DEBUG_OUTPUT);
    d->api.Enable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
    set_callback(debug_message, d);
}

static tb_rhi_result device_create(struct tb_window *window, const tb_rhi_device_options *options,
                                   void **state, tb_rhi_device_info *info, tb_rhi_error *error)
{
    gl_device *const d = TB_NEW(gl_device);
    tb_rhi_result result = tb_gl_context_open(window, options->validation, &d->context, error);
    if (result == TB_RHI_OK)
    {
        result = load_api(d, error);
    }
    if (result != TB_RHI_OK)
    {
        tb_gl_context_close(d->context);
        tb_free(d);
        return result;
    }
    tb_gl_enter(d);
    gl_api *const g = &d->api;
    GLint maximum = 0;
    g->GetIntegerv(GL_MAX_TEXTURE_SIZE, &maximum);
    info->software = tb_gl_context_is_software(d->context);
    if (options->adapter == TB_RHI_ADAPTER_SOFTWARE && !info->software)
    {
        tb_gl_leave(d);
        tb_gl_context_close(d->context);
        tb_free(d);
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "OpenGL did not provide a software adapter");
    }
    d->log = options->log;
    if (options->validation)
    {
        enable_debug_output(d);
    }
    d->view_count = info->bindless_resources;
    d->sampler_count = info->bindless_samplers;
    d->views = tb_calloc(d->view_count, sizeof(*d->views));
    d->samplers = tb_calloc(d->sampler_count, sizeof(*d->samplers));
    info->max_texture_size = (uint32_t)maximum;
    info->features = TB_RHI_FEATURE_HEAP_INDICES | TB_RHI_FEATURE_RASTER_ONLY;
    info->timestamp_frequency = tb_gl_clock(d);
    info->features |= info->timestamp_frequency != 0 ? TB_RHI_FEATURE_TIMESTAMPS : 0u;
    (void)tb_fmt_buffer(info->adapter, sizeof(info->adapter), "%s",
                        (const char *)g->GetString(GL_RENDERER));
    GLint extensions = 0;
    g->GetIntegerv(GL_NUM_EXTENSIONS, &extensions);
    for (GLint i = 0; i < extensions; i++)
    {
        if (tb_str_equal((const char *)g->GetStringi(GL_EXTENSIONS, (GLuint)i),
                         "GL_EXT_texture_filter_anisotropic"))
        {
            g->GetFloatv(0x84ff, &d->max_anisotropy);
        }
    }
    /* An optional sky can leave its cube index unset. Keep the sampler
     * complete even when the shader branch does not read it. */
    const unsigned char black[4] = {0};
    g->GenTextures(1, &d->empty_cube);
    g->BindTexture(GL_TEXTURE_CUBE_MAP, d->empty_cube);
    g->TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_LEVEL, 0);
    for (unsigned face = 0; face < 6; face++)
    {
        g->TexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, 0, GL_RGBA8, 1, 1, 0, GL_RGBA,
                      GL_UNSIGNED_BYTE, black);
    }
    /* The core profile draws depth alone without a fragment shader. Apple's
     * driver refuses the draw, so such a pipeline is given one that does
     * nothing. */
    const char *const nothing = "#version 410 core\nvoid main() {}\n";
    d->no_pixels = g->CreateShader(GL_FRAGMENT_SHADER);
    g->ShaderSource(d->no_pixels, 1, &nothing, NULL);
    g->CompileShader(d->no_pixels);
    g->GenVertexArrays(1, &d->vao);
    g->BindVertexArray(d->vao);
    g->GenBuffers(1, &d->push);
    g->BindBuffer(GL_UNIFORM_BUFFER, d->push);
    g->BufferData(GL_UNIFORM_BUFFER, TB_RHI_PUSH_CONSTANT_BYTES, NULL, GL_STREAM_DRAW);
    /* Keep normalized color conversion reproducible across contexts. */
    g->Disable(GL_DITHER);
    /* Cube maps are filtered across the edges of their faces, as elsewhere. */
    g->Enable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
    g->Enable(GL_FRAMEBUFFER_SRGB);
    tb_gl_leave(d);
    *state = d;
    return TB_RHI_OK;
}
static void device_destroy(void *state)
{
    gl_device *const d = state;
    /* Closing this private context releases its command encoder's objects. */
    tb_gl_context_close(d->context);
    tb_gl_release_stamps(d);
    tb_free(d->samplers);
    tb_free(d->views);
    tb_free(d);
}

gl_format tb_gl_format(tb_rhi_format format)
{
    static const gl_format formats[TB_RHI_FORMAT_COUNT] = {
        [TB_RHI_FORMAT_R8_UNORM] = {GL_R8, GL_RED, GL_UNSIGNED_BYTE, 1},
        [TB_RHI_FORMAT_R8G8_UNORM] = {GL_RG8, GL_RG, GL_UNSIGNED_BYTE, 2},
        [TB_RHI_FORMAT_R8G8B8A8_UNORM] = {GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 4},
        [TB_RHI_FORMAT_R8G8B8A8_SRGB] = {GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE, 4},
        [TB_RHI_FORMAT_B8G8R8A8_UNORM] = {GL_RGBA8, GL_BGRA, GL_UNSIGNED_BYTE, 4},
        [TB_RHI_FORMAT_B8G8R8A8_SRGB] = {GL_SRGB8_ALPHA8, GL_BGRA, GL_UNSIGNED_BYTE, 4},
        [TB_RHI_FORMAT_R10G10B10A2_UNORM] = {GL_RGB10_A2, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV,
                                             4},
        [TB_RHI_FORMAT_R11G11B10_FLOAT] = {GL_R11F_G11F_B10F, GL_RGB,
                                           GL_UNSIGNED_INT_10F_11F_11F_REV, 3},
        [TB_RHI_FORMAT_R16_FLOAT] = {GL_R16F, GL_RED, GL_HALF_FLOAT, 1},
        [TB_RHI_FORMAT_R16G16_FLOAT] = {GL_RG16F, GL_RG, GL_HALF_FLOAT, 2},
        [TB_RHI_FORMAT_R16G16B16A16_FLOAT] = {GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, 4},
        [TB_RHI_FORMAT_R16_UINT] = {GL_R16UI, GL_RED_INTEGER, GL_UNSIGNED_SHORT, 1},
        [TB_RHI_FORMAT_R32_UINT] = {GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, 1},
        [TB_RHI_FORMAT_R32_FLOAT] = {GL_R32F, GL_RED, GL_FLOAT, 1},
        [TB_RHI_FORMAT_R32G32_FLOAT] = {GL_RG32F, GL_RG, GL_FLOAT, 2},
        [TB_RHI_FORMAT_R32G32B32_FLOAT] = {GL_RGB32F, GL_RGB, GL_FLOAT, 3},
        [TB_RHI_FORMAT_R32G32B32A32_FLOAT] = {GL_RGBA32F, GL_RGBA, GL_FLOAT, 4},
        [TB_RHI_FORMAT_D32_FLOAT] = {GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT, 1},
        [TB_RHI_FORMAT_D24_UNORM_S8_UINT] = {GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL,
                                             GL_UNSIGNED_INT_24_8, 1}};
    return formats[format];
}
static tb_rhi_result buffer_create(void *state, const tb_rhi_buffer_desc *desc,
                                   tb_rhi_indices indices, void **object, tb_rhi_error *error)
{
    gl_device *const d = state;
    if (desc->size > PTRDIFF_MAX)
    {
        return tb_rhi_fail(error, TB_RHI_OUT_OF_MEMORY,
                           "OpenGL buffer exceeds the host address range");
    }
    gl_buffer *const b = TB_NEW(gl_buffer);
    b->size = desc->size;
    b->index = indices.read;
    tb_gl_enter(d);
    gl_api *const g = &d->api;
    g->GenBuffers(1, &b->name);
    g->BindBuffer(GL_COPY_WRITE_BUFFER, b->name);
    g->BufferData(GL_COPY_WRITE_BUFFER, (GLsizeiptr)desc->size, NULL,
                  desc->memory == TB_RHI_MEMORY_READBACK ? GL_STREAM_READ : GL_DYNAMIC_DRAW);
    if (indices.read != TB_RHI_NO_INDEX)
    {
        g->GenTextures(1, &b->texture);
        g->BindTexture(GL_TEXTURE_BUFFER, b->texture);
        g->TexBuffer(GL_TEXTURE_BUFFER, GL_R32UI, b->name);
    }
    const GLenum status = g->GetError();
    if (status != GL_NO_ERROR)
    {
        g->DeleteTextures(1, &b->texture);
        g->DeleteBuffers(1, &b->name);
        tb_gl_leave(d);
        tb_free(b);
        return tb_rhi_fail(error, TB_RHI_OUT_OF_MEMORY, "OpenGL buffer allocation failed (0x%x)",
                           status);
    }
    if (b->index != TB_RHI_NO_INDEX)
    {
        d->views[b->index] = (gl_view){b->texture, GL_TEXTURE_BUFFER};
    }
    tb_gl_leave(d);
    *object = b;
    return TB_RHI_OK;
}
static void buffer_destroy(void *state, void *object)
{
    gl_device *const d = state;
    gl_buffer *const b = object;
    tb_gl_enter(d);
    if (b->index != TB_RHI_NO_INDEX)
    {
        d->views[b->index] = (gl_view){0};
    }
    tb_gl_resolve_stamps(d, b, false);
    d->api.DeleteTextures(1, &b->texture);
    d->api.DeleteBuffers(1, &b->name);
    tb_gl_leave(d);
    tb_free(b);
}
static void buffer_write(void *state, void *object, uint64_t offset, const void *data, size_t size)
{
    gl_device *const d = state;
    const gl_buffer *const b = object;
    tb_gl_enter(d);
    d->api.BindBuffer(GL_COPY_WRITE_BUFFER, b->name);
    d->api.BufferSubData(GL_COPY_WRITE_BUFFER, (GLintptr)offset, (GLsizeiptr)size, data);
    tb_gl_leave(d);
}
static void buffer_read(void *state, void *object, uint64_t offset, void *data, size_t size)
{
    gl_device *const d = state;
    const gl_buffer *const b = object;
    tb_gl_enter(d);
    tb_gl_resolve_stamps(d, b, true);
    d->api.BindBuffer(GL_COPY_READ_BUFFER, b->name);
    d->api.GetBufferSubData(GL_COPY_READ_BUFFER, (GLintptr)offset, (GLsizeiptr)size, data);
    tb_gl_leave(d);
}
static tb_rhi_result texture_create(void *state, const tb_rhi_texture_desc *desc,
                                    tb_rhi_indices indices, void **object, tb_rhi_error *error)
{
    gl_device *const d = state;
    if (desc->samples > 1 || (desc->kind == TB_RHI_TEXTURE_CUBE && desc->layers != 6))
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE,
                           "OpenGL raster targets support single-sample images and six-face cubes");
    }
    const gl_format fmt = tb_gl_format(desc->format);
    gl_texture *const t = TB_NEW(gl_texture);
    t->desc = *desc;
    t->desc.name = NULL;
    t->index = indices.read;
    const GLenum target = desc->kind == TB_RHI_TEXTURE_CUBE ? GL_TEXTURE_CUBE_MAP
                          : desc->layers > 1                ? GL_TEXTURE_2D_ARRAY
                                                            : GL_TEXTURE_2D;
    t->view.target = target;
    tb_gl_enter(d);
    gl_api *const g = &d->api;
    g->BindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    g->GenTextures(1, &t->view.name);
    g->BindTexture(target, t->view.name);
    g->TexParameteri(target, GL_TEXTURE_MAX_LEVEL, (GLint)(desc->mips - 1));
    g->TexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    g->TexParameteri(target, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    for (uint32_t mip = 0; mip < desc->mips; mip++)
    {
        const GLsizei w = (GLsizei)tb_rhi_mip_size(desc->width, mip),
                      h = (GLsizei)tb_rhi_mip_size(desc->height, mip);
        if (target == GL_TEXTURE_2D_ARRAY)
        {
            g->TexImage3D(target, (GLint)mip, fmt.internal, w, h, (GLsizei)desc->layers, 0,
                          fmt.channels, fmt.type, NULL);
        }
        else
        {
            for (uint32_t face = 0; face < desc->layers; face++)
            {
                g->TexImage2D(target == GL_TEXTURE_CUBE_MAP ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + face
                                                            : target,
                              (GLint)mip, fmt.internal, w, h, 0, fmt.channels, fmt.type, NULL);
            }
        }
    }
    const GLenum status = g->GetError();
    if (status != GL_NO_ERROR)
    {
        g->DeleteTextures(1, &t->view.name);
        tb_gl_leave(d);
        tb_free(t);
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "OpenGL texture allocation failed (0x%x)",
                           status);
    }
    if (indices.read != TB_RHI_NO_INDEX)
    {
        d->views[indices.read] = t->view;
    }
    tb_gl_leave(d);
    *object = t;
    return TB_RHI_OK;
}
static void texture_destroy(void *state, void *object)
{
    gl_device *const d = state;
    gl_texture *const t = object;
    tb_gl_enter(d);
    if (t->index != TB_RHI_NO_INDEX)
    {
        d->views[t->index] = (gl_view){0};
    }
    d->api.DeleteTextures(1, &t->view.name);
    tb_gl_leave(d);
    tb_free(t);
}
static tb_rhi_result sampler_create(void *state, const tb_rhi_sampler_desc *desc,
                                    tb_rhi_indices indices, void **object, tb_rhi_error *error)
{
    gl_device *const d = state;
    gl_sampler *const s = TB_NEW(gl_sampler);
    s->index = indices.read;
    tb_gl_enter(d);
    gl_api *const g = &d->api;
    g->GenSamplers(1, &s->name);
    const GLint wrap[] = {GL_REPEAT, GL_MIRRORED_REPEAT, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_BORDER};
    const GLint filters[2][2] = {{GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR_MIPMAP_NEAREST},
                                 {GL_NEAREST_MIPMAP_LINEAR, GL_NEAREST_MIPMAP_NEAREST}};
    g->SamplerParameteri(s->name, GL_TEXTURE_MIN_FILTER,
                         filters[desc->min_filter][desc->mip_filter]);
    g->SamplerParameteri(s->name, GL_TEXTURE_MAG_FILTER,
                         desc->mag_filter == TB_RHI_FILTER_LINEAR ? GL_LINEAR : GL_NEAREST);
    g->SamplerParameteri(s->name, GL_TEXTURE_WRAP_S, wrap[desc->address_u]);
    g->SamplerParameteri(s->name, GL_TEXTURE_WRAP_T, wrap[desc->address_v]);
    g->SamplerParameteri(s->name, GL_TEXTURE_WRAP_R, wrap[desc->address_w]);
    g->SamplerParameterf(s->name, GL_TEXTURE_LOD_BIAS, desc->mip_bias);
    if (desc->compare)
    {
        g->SamplerParameteri(s->name, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
        g->SamplerParameteri(s->name, GL_TEXTURE_COMPARE_FUNC,
                             (GLint)GL_NEVER + (GLint)desc->compare_op);
    }
    if (d->max_anisotropy >= 1.0f && desc->anisotropy > 1)
    {
        g->SamplerParameterf(s->name, 0x84fe,
                             (float)desc->anisotropy > d->max_anisotropy ? d->max_anisotropy
                                                                         : (float)desc->anisotropy);
    }
    const GLenum status = g->GetError();
    if (status != GL_NO_ERROR)
    {
        g->DeleteSamplers(1, &s->name);
        tb_gl_leave(d);
        tb_free(s);
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "OpenGL sampler failed (0x%x)", status);
    }
    d->samplers[s->index] = s->name;
    tb_gl_leave(d);
    *object = s;
    return TB_RHI_OK;
}
static void sampler_destroy(void *state, void *object)
{
    gl_device *const d = state;
    gl_sampler *const s = object;
    tb_gl_enter(d);
    d->samplers[s->index] = 0;
    d->api.DeleteSamplers(1, &s->name);
    tb_gl_leave(d);
    tb_free(s);
}

static tb_rhi_result shader_create(void *state, const tb_rhi_shader_desc *desc, void **object,
                                   tb_rhi_error *error)
{
    gl_device *const d = state;
    /* A compute shader is a capability OpenGL 4.1 lacks; source too long
     * for the API, or source it does not compile, is the caller's input
     * refused, the same result as every backend gives (decision 0037). */
    if (desc->stage == TB_RHI_STAGE_COMPUTE)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "OpenGL 4.1 has no compute shaders");
    }
    if (desc->size > INT_MAX)
    {
        return tb_rhi_fail(error, TB_RHI_SYSTEM_ERROR,
                           "OpenGL takes shader source of at most INT_MAX bytes");
    }
    gl_shader *const shader = TB_NEW(gl_shader);
    tb_gl_enter(d);
    gl_api *const g = &d->api;
    shader->name =
        g->CreateShader(desc->stage == TB_RHI_STAGE_VERTEX ? GL_VERTEX_SHADER : GL_FRAGMENT_SHADER);
    const char *const source = desc->code;
    const GLint size = (GLint)desc->size;
    g->ShaderSource(shader->name, 1, &source, &size);
    g->CompileShader(shader->name);
    GLint compiled = 0;
    g->GetShaderiv(shader->name, GL_COMPILE_STATUS, &compiled);
    if (!compiled)
    {
        char log[TB_RHI_MESSAGE_CAPACITY] = {0};
        g->GetShaderInfoLog(shader->name, sizeof(log), NULL, log);
        g->DeleteShader(shader->name);
        tb_free(shader);
        tb_gl_leave(d);
        return tb_rhi_fail(error, TB_RHI_SYSTEM_ERROR, "GLSL %s: %s", desc->entry, log);
    }
    tb_gl_leave(d);
    *object = shader;
    return TB_RHI_OK;
}
static void shader_destroy(void *state, void *object)
{
    gl_device *const d = state;
    gl_shader *const s = object;
    tb_gl_enter(d);
    d->api.DeleteShader(s->name);
    tb_gl_leave(d);
    tb_free(s);
}

/* The driver removes unused uniforms. Reflect only the combined texture
 * units it retained, reading their draw-time index sources from the shader. */
static bool stage_bindings(gl_device *d, gl_pipeline *p, const tb_rhi_shader_desc *shader,
                           unsigned stage, GLint *unit)
{
    if (!shader)
    {
        return true;
    }
    const char *const prefix = stage ? "tb_f" : "tb_v";
    gl_stage *const stage_data = &p->stages[stage];
    gl_api *const g = &d->api;
    for (unsigned i = 0; i <= TB_RHI_CONSTANT_BUFFER_SLOTS; i++)
    {
        char name[24] = {0};
        (void)tb_fmt_buffer(name, sizeof(name), "%sb%u", prefix, i);
        const GLuint block = g->GetUniformBlockIndex(p->name, name);
        if (block != GL_INVALID_INDEX)
        {
            g->UniformBlockBinding(p->name, block, i);
        }
    }
    const char *line = shader->code;
    const char *const end = line + shader->size;
    while (line < end)
    {
        const char *const newline = memchr(line, '\n', (size_t)(end - line));
        const char *const stop = newline ? newline : end;
        const char label[] = "// gl_bind ";
        if ((size_t)(stop - line) >= sizeof(label) - 1 && !memcmp(line, label, sizeof(label) - 1))
        {
            uint32_t fields[4] = {0};
            const char *at = line + sizeof(label) - 1;
            for (unsigned i = 0; i < 4; i++)
            {
                if (at == stop || *at < '0' || *at > '9')
                {
                    return false;
                }
                do
                {
                    const uint32_t digit = (uint32_t)(*at - '0');
                    if (fields[i] > (UINT32_MAX - digit) / 10u)
                    {
                        return false;
                    }
                    fields[i] = fields[i] * 10 + digit;
                    at++;
                } while (at < stop && *at >= '0' && *at <= '9');
                if (i < 3 && (at == stop || *at++ != ' '))
                {
                    return false;
                }
            }
            if (at != stop || stage_data->count >= 32 || fields[1] > 2 || fields[2] % 4 ||
                (fields[0] != 0 && fields[0] != 1 && fields[0] != 3 && fields[0] != 6))
            {
                return false;
            }
            gl_binding binding = {
                .heap = fields[0], .buffer = fields[1], .offset = fields[2], .unit = -1};
            if (binding.heap != 6)
            {
                char name[48] = {0};
                (void)tb_fmt_buffer(name, sizeof(name), "%sh%u[%u]", prefix, binding.heap,
                                    fields[3]);
                GLint location = g->GetUniformLocation(p->name, name);
                if (location < 0)
                {
                    line = newline ? newline + 1 : end;
                    continue;
                }
                binding.unit = (*unit)++;
                g->Uniform1i(location, binding.unit);
            }
            stage_data->bindings[stage_data->count++] = binding;
        }
        line = newline ? newline + 1 : end;
    }
    return true;
}
static tb_rhi_result pipeline_create(void *state, const tb_rhi_graphics_pipeline_ref *ref,
                                     void **object, tb_rhi_error *error)
{
    gl_device *const d = state;
    gl_pipeline *const p = TB_NEW(gl_pipeline);
    p->desc = *ref->desc;
    p->desc.name = NULL;
    p->desc.attributes = p->attributes;
    tb_gl_enter(d);
    gl_api *const g = &d->api;
    p->name = g->CreateProgram();
    g->AttachShader(p->name, ((const gl_shader *)ref->vertex)->name);
    g->AttachShader(p->name, ref->pixel ? ((const gl_shader *)ref->pixel)->name : d->no_pixels);
    g->LinkProgram(p->name);
    GLint linked = 0;
    g->GetProgramiv(p->name, GL_LINK_STATUS, &linked);
    tb_rhi_result result = TB_RHI_OK;
    if (!linked)
    {
        char log[TB_RHI_MESSAGE_CAPACITY] = {0};
        g->GetProgramInfoLog(p->name, sizeof(log), NULL, log);
        result =
            tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "GLSL program %s: %s", ref->desc->name, log);
        goto failed;
    }
    g->UseProgram(p->name);
    p->first_instance = g->GetUniformLocation(p->name, "tb_first_instance");
    GLint unit = 0;
    if (!stage_bindings(d, p, ref->vertex_desc, 0, &unit) ||
        !stage_bindings(d, p, ref->pixel_desc, 1, &unit))
    {
        result = tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "Invalid OpenGL shader bindings");
        goto failed;
    }
    for (uint32_t i = 0; i < p->desc.attribute_count; i++)
    {
        const tb_rhi_vertex_attribute *const a = &ref->desc->attributes[i];
        char name[TB_RHI_NAME_CAPACITY + 16] = {0};
        (void)tb_fmt_buffer(name, sizeof(name), "a_%s%u", a->semantic, a->semantic_index);
        p->locations[i] = g->GetAttribLocation(p->name, name);
        if (p->locations[i] < 0 && !a->semantic_index)
        {
            (void)tb_fmt_buffer(name, sizeof(name), "a_%s", a->semantic);
            p->locations[i] = g->GetAttribLocation(p->name, name);
        }
        p->attributes[i] = *a;
        p->attributes[i].semantic = NULL;
    }
    tb_gl_leave(d);
    *object = p;
    return TB_RHI_OK;
failed:
    g->DeleteProgram(p->name);
    tb_gl_leave(d);
    tb_free(p);
    return result;
}
static tb_rhi_result compute_create(void *state, const tb_rhi_compute_pipeline_desc *desc,
                                    void *shader, const tb_rhi_shader_desc *code, void **object,
                                    tb_rhi_error *error)
{
    (void)state;
    (void)desc;
    (void)shader;
    (void)code;
    (void)object;
    return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "OpenGL 4.1 has no compute stage");
}
static void pipeline_destroy(void *state, void *object)
{
    gl_device *const d = state;
    gl_pipeline *const p = object;
    tb_gl_enter(d);
    d->api.DeleteProgram(p->name);
    tb_gl_leave(d);
    tb_free(p);
}
void tb_gl_attach_image(gl_device *d, GLenum target, GLenum attachment, const gl_texture *t,
                        uint32_t mip, uint32_t layer)
{
    if (t->view.target == GL_TEXTURE_2D_ARRAY)
    {
        d->api.FramebufferTextureLayer(target, attachment, t->view.name, (GLint)mip, (GLint)layer);
    }
    else
    {
        d->api.FramebufferTexture2D(target, attachment,
                                    t->view.target == GL_TEXTURE_CUBE_MAP
                                        ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + layer
                                        : GL_TEXTURE_2D,
                                    t->view.name, (GLint)mip);
    }
}
typedef struct gl_chain
{
    tb_window *window;
    tb_rhi_swap_chain_images images;
    uint32_t current;
} gl_chain;
static void release_images(gl_device *d, tb_rhi_swap_chain_images *images)
{
    for (uint32_t i = 0; i < images->count; i++)
    {
        if (images->objects[i])
        {
            texture_destroy(d, images->objects[i]);
        }
    }
}
static tb_rhi_result chain_resize(void *state, void *object, uint32_t width, uint32_t height,
                                  bool vsync, tb_rhi_swap_chain_images *images, tb_rhi_error *error)
{
    gl_device *const d = state;
    gl_chain *const chain = object;
    tb_window_state window = {0};
    tb_window_state_of(chain->window, &window);
    tb_rhi_swap_chain_images next = {.width = width ? width : window.pixel_width,
                                     .height = height ? height : window.pixel_height,
                                     .count = chain->images.count,
                                     .format = chain->images.format};
    if (!next.width || !next.height)
    {
        return tb_rhi_fail(error, TB_RHI_UNAVAILABLE, "OpenGL window has no backing pixels");
    }
    tb_mutex_lock(&d->lock);
    tb_rhi_result result = tb_gl_context_update(d->context, error);
    if (result == TB_RHI_OK)
    {
        result = tb_gl_context_vsync(d->context, vsync, error);
    }
    tb_mutex_unlock(&d->lock);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    for (uint32_t i = 0; i < next.count; i++)
    {
        const tb_rhi_texture_desc desc = {.width = next.width,
                                          .height = next.height,
                                          .format = next.format,
                                          .mips = 1,
                                          .layers = 1,
                                          .samples = 1,
                                          .usage = TB_RHI_TEXTURE_RENDER_TARGET};
        result = texture_create(d, &desc,
                                (tb_rhi_indices){.read = TB_RHI_NO_INDEX, .write = TB_RHI_NO_INDEX},
                                &next.objects[i], error);
        if (result != TB_RHI_OK)
        {
            release_images(d, &next);
            return result;
        }
    }
    release_images(d, &chain->images);
    chain->current = 0;
    chain->images = next;
    *images = next;
    return TB_RHI_OK;
}
static tb_rhi_result chain_create(void *state, tb_window *window,
                                  const tb_rhi_swap_chain_desc *desc, void **object,
                                  tb_rhi_swap_chain_images *images, tb_rhi_error *error)
{
    gl_device *const d = state;
    tb_mutex_lock(&d->lock);
    tb_rhi_result result = tb_gl_context_attach(d->context, window, error);
    tb_mutex_unlock(&d->lock);
    if (result != TB_RHI_OK)
    {
        return result;
    }
    gl_chain *const chain = TB_NEW(gl_chain);
    chain->window = window;
    chain->images.count = desc->images;
    chain->images.format = desc->format;
    result = chain_resize(d, chain, 0, 0, desc->vsync, images, error);
    if (result != TB_RHI_OK)
    {
        tb_mutex_lock(&d->lock);
        tb_gl_context_detach(d->context);
        tb_mutex_unlock(&d->lock);
        tb_free(chain);
        return result;
    }
    *object = chain;
    return TB_RHI_OK;
}
static void chain_destroy(void *state, void *object)
{
    gl_device *const d = state;
    gl_chain *const chain = object;
    release_images(d, &chain->images);
    tb_mutex_lock(&d->lock);
    tb_gl_context_detach(d->context);
    tb_mutex_unlock(&d->lock);
    tb_free(chain);
}
static uint32_t chain_current(void *state, void *object)
{
    (void)state;
    return ((const gl_chain *)object)->current;
}
static tb_rhi_result chain_present(void *state, void *object)
{
    gl_device *const d = state;
    gl_chain *const chain = object;
    gl_api *const g = &d->api;
    tb_window_state size = {0};
    tb_window_state_of(chain->window, &size);
    tb_gl_enter(d);
    GLuint source = 0;
    g->GenFramebuffers(1, &source);
    g->BindFramebuffer(GL_READ_FRAMEBUFFER, source);
    tb_gl_attach_image(d, GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                       chain->images.objects[chain->current], 0, 0);
    g->ReadBuffer(GL_COLOR_ATTACHMENT0);
    g->BindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    g->Disable(GL_SCISSOR_TEST);
    g->Disable(GL_FRAMEBUFFER_SRGB);
    g->BlitFramebuffer(0, 0, (GLint)chain->images.width, (GLint)chain->images.height, 0,
                       (GLint)size.pixel_height, (GLint)size.pixel_width, 0, GL_COLOR_BUFFER_BIT,
                       GL_NEAREST);
    g->Enable(GL_FRAMEBUFFER_SRGB);
    g->DeleteFramebuffers(1, &source);
    const tb_rhi_result result =
        g->GetError() == GL_NO_ERROR ? tb_gl_context_present(d->context, NULL) : TB_RHI_DEVICE_LOST;
    tb_gl_leave(d);
    chain->current = (chain->current + 1) % chain->images.count;
    return result;
}

const tb_rhi_backend_table tb_rhi_gl_backend = {
    .backend = TB_RHI_BACKEND_OPENGL,
    .device_create = device_create,
    .device_destroy = device_destroy,
    .buffer_create = buffer_create,
    .buffer_destroy = buffer_destroy,
    .buffer_write = buffer_write,
    .buffer_read = buffer_read,
    .texture_create = texture_create,
    .texture_destroy = texture_destroy,
    .sampler_create = sampler_create,
    .sampler_destroy = sampler_destroy,
    .shader_create = shader_create,
    .shader_destroy = shader_destroy,
    .graphics_pipeline_create = pipeline_create,
    .compute_pipeline_create = compute_create,
    .pipeline_destroy = pipeline_destroy,
    .swap_chain_create = chain_create,
    .swap_chain_resize = chain_resize,
    .swap_chain_destroy = chain_destroy,
    .swap_chain_present = chain_present,
    .swap_chain_current = chain_current,
    .list_begin = tb_gl_list_begin,
    .list_discard = tb_gl_list_discard,
    .cmd_begin_pass = tb_gl_cmd_begin_pass,
    .cmd_end_pass = tb_gl_cmd_end_pass,
    .cmd_viewport = tb_gl_cmd_viewport,
    .cmd_scissor = tb_gl_cmd_scissor,
    .cmd_pipeline = tb_gl_cmd_pipeline,
    .cmd_push_constants = tb_gl_cmd_push_constants,
    .cmd_constant_buffer = tb_gl_cmd_constant_buffer,
    .cmd_vertex_buffer = tb_gl_cmd_vertex_buffer,
    .cmd_index_buffer = tb_gl_cmd_index_buffer,
    .cmd_draw = tb_gl_cmd_draw,
    .cmd_draw_indexed = tb_gl_cmd_draw_indexed,
    .cmd_copy_buffer = tb_gl_cmd_copy_buffer,
    .cmd_copy_buffer_to_texture = tb_gl_cmd_copy_buffer_to_texture,
    .cmd_copy_texture_to_buffer = tb_gl_cmd_copy_texture_to_buffer,
    .cmd_barriers = tb_gl_cmd_barriers,
    .cmd_timestamp = tb_gl_cmd_timestamp,
    .cmd_begin_marker = tb_gl_cmd_begin_marker,
    .cmd_end_marker = tb_gl_cmd_end_marker,
    .cmd_dispatch = tb_gl_cmd_dispatch,
    .submit = tb_gl_submit,
    .completed = tb_gl_completed,
    .wait = tb_gl_wait,
};
