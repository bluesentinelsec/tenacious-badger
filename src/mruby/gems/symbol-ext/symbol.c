#include "gems.h"

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/internal.h>
#include <mruby/presym.h>
#include <mruby/string.h>

/*
 *  call-seq:
 *     Symbol.all_symbols    => array
 *
 *  Returns an array of all the symbols currently in Ruby's symbol
 *  table.
 *
 *     Symbol.all_symbols.size    #=> 903
 *     Symbol.all_symbols[1,20]   #=> [:floor, :ARGV, :Binding, :symlink,
 *                                     :chown, :EOFError, :$;, :String,
 *                                     :LOCK_SH, :"setuid?", :$<,
 *                                     :default_proc, :compact, :extend,
 *                                     :Tms, :getwd, :$=, :ThreadGroup,
 *                                     :wait2, :$>]
 */

/*
 * call-seq:
 *   sym.length    -> integer
 *
 * Same as <code>sym.to_s.length</code>.
 */
static mrb_value mrb_sym_length(mrb_state *mrb, mrb_value self)
{
    mrb_int len;
    mrb_int byte_len;
    const char *name = mrb_sym_name_len(mrb, mrb_symbol(self), &byte_len);
    len = mrb_utf8_strlen(name, byte_len);
    return mrb_fixnum_value(len);
}

void mrb_mruby_symbol_ext_gem_init(mrb_state *mrb)
{
    struct RClass *s = mrb->symbol_class;
    mrb_define_method_id(mrb, s, MRB_SYM(length), mrb_sym_length, MRB_ARGS_NONE());
    mrb_define_method_id(mrb, s, MRB_SYM(size), mrb_sym_length, MRB_ARGS_NONE());
}

void mrb_mruby_symbol_ext_gem_final(mrb_state *mrb)
{
    (void)mrb;
}
