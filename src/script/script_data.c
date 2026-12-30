/* Badger::Data: the files of a project's data/ directory, read through the
 * state's VFS (docs/scripting.md). `badger run` and `badger test` see them in
 * the project's directory, and a program `badger build` made sees them in
 * its package, by the same names, so a program reads its data the same way
 * in development and once shipped. Thin: each method is the VFS's query or
 * read of "data/" and the name. */
#include "script_internal.h"

#include "badger/str.h"
#include "badger/stream.h"
#include "badger/vfs.h"

#include <mruby.h>
#include <mruby/class.h>
#include <mruby/error.h>
#include <mruby/string.h>

#include <stdbool.h>
#include <stddef.h>

/* Where a project's data files are in the VFS. */
#define TB_SCRIPT_DATA_DIRECTORY "data/"

/* Badger::Data::Error, what the module raises. */
static struct RClass *tb_script_data_error(mrb_state *mrb)
{
    struct RClass *badger = mrb_module_get(mrb, "Badger");
    struct RClass *data = mrb_module_get_under(mrb, badger, "Data");
    return mrb_class_get_under(mrb, data, "Error");
}

/* The VFS name of a data file, "data/<name>", kept in the state so that a
 * raise leaks nothing. */
static mrb_value tb_script_data_path(mrb_state *mrb, const char *name)
{
    mrb_value path = mrb_str_new_lit(mrb, TB_SCRIPT_DATA_DIRECTORY);
    mrb_str_cat_cstr(mrb, path, name);
    return path;
}

/* Raises Badger::Data::Error for what the VFS answered about a name. */
static mrb_noreturn void tb_script_data_raise(mrb_state *mrb, const char *name,
                                              tb_vfs_result result)
{
    struct RClass *error = tb_script_data_error(mrb);
    if (result == TB_VFS_INVALID)
    {
        mrb_raisef(mrb, error,
                   "%s is not the name of a data file: give a path under data/, its "
                   "parts between single slashes",
                   name);
    }
    if (result == TB_VFS_NOT_FOUND)
    {
        mrb_raisef(mrb, error, "no data file %s: data/%s is missing", name, name);
    }
    if (result == TB_VFS_NOT_A_FILE)
    {
        mrb_raisef(mrb, error, "data/%s is a directory, not a file", name);
    }
    mrb_raisef(mrb, error, "data/%s could not be read: %s", name, tb_vfs_result_name(result));
}

/* Badger::Data.read(name): the bytes of data/<name>, as a String. */
static mrb_value tb_script_data_read(mrb_state *mrb, mrb_value self)
{
    (void)self;
    const char *name = NULL;
    mrb_get_args(mrb, "z", &name);
    tb_script *script = (tb_script *)mrb->ud;
    mrb_value path = tb_script_data_path(mrb, name);
    const char *vfs_name = RSTRING_PTR(path);
    const size_t vfs_length = (size_t)RSTRING_LEN(path);
    tb_vfs_info info = TB_ZERO;
    tb_vfs_result queried = tb_vfs_query(script->vfs, vfs_name, vfs_length, &info);
    if (queried == TB_VFS_OK && info.kind != TB_VFS_FILE)
    {
        queried = TB_VFS_NOT_A_FILE;
    }
    if (queried != TB_VFS_OK)
    {
        tb_script_data_raise(mrb, name, queried);
    }
    if (info.size > TB_SCRIPT_MOST_DATA)
    {
        mrb_raisef(mrb, tb_script_data_error(mrb),
                   "data/%s is larger than a script reads at once, %d MiB", name,
                   (int)(TB_SCRIPT_MOST_DATA >> 20));
    }
    /* The string first: making it may raise, and nothing is open yet. */
    const size_t size = (size_t)info.size;
    mrb_value bytes = mrb_str_new(mrb, NULL, (mrb_int)size);
    tb_stream stream = {0};
    tb_vfs_result opened = tb_vfs_open(script->vfs, vfs_name, vfs_length, NULL, &stream);
    if (opened != TB_VFS_OK)
    {
        tb_script_data_raise(mrb, name, opened);
    }
    tb_stream_result read = tb_stream_read_exact(&stream, RSTRING_PTR(bytes), size);
    (void)tb_stream_close(&stream);
    if (read != TB_STREAM_OK)
    {
        tb_script_data_raise(mrb, name, TB_VFS_INPUT_FAILED);
    }
    return bytes;
}

/* Badger::Data.exist?(name): whether data/<name> is a file. */
static mrb_value tb_script_data_exist(mrb_state *mrb, mrb_value self)
{
    (void)self;
    const char *name = NULL;
    mrb_get_args(mrb, "z", &name);
    tb_script *script = (tb_script *)mrb->ud;
    mrb_value path = tb_script_data_path(mrb, name);
    tb_vfs_info info = TB_ZERO;
    tb_vfs_result queried =
        tb_vfs_query(script->vfs, RSTRING_PTR(path), (size_t)RSTRING_LEN(path), &info);
    if (queried == TB_VFS_INVALID)
    {
        tb_script_data_raise(mrb, name, queried);
    }
    return mrb_bool_value(queried == TB_VFS_OK && info.kind == TB_VFS_FILE);
}

static mrb_value tb_script_data_define_body(mrb_state *mrb, void *userdata)
{
    (void)userdata;
    struct RClass *badger = mrb_module_get(mrb, "Badger");
    struct RClass *error = mrb_class_get_under(mrb, badger, "Error");
    struct RClass *data = mrb_define_module_under(mrb, badger, "Data");
    mrb_define_class_under(mrb, data, "Error", error);
    mrb_define_module_function(mrb, data, "read", tb_script_data_read, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, data, "exist?", tb_script_data_exist, MRB_ARGS_REQ(1));
    return mrb_nil_value();
}

tb_script_result tb_script_data_define(tb_script *script)
{
    mrb_state *mrb = script->mrb;
    mrb_bool raised = FALSE;
    mrb_value exception = mrb_protect_error(mrb, tb_script_data_define_body, NULL, &raised);
    if (raised)
    {
        mrb->exc = mrb_obj_ptr(exception);
        return tb_script_fail_raised(script);
    }
    return TB_SCRIPT_OK;
}
