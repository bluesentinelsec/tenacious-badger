/* What a feature's definition is: Ruby it defines in a state, given the
 * state's tb_script as `userdata`. It runs protected, and may raise. Each is
 * compiled in when CMake's TB_SCRIPT_FEATURES lists it. */
#ifndef TB_SCRIPT_FEATURE_H
#define TB_SCRIPT_FEATURE_H

#include <mruby.h>

typedef mrb_value tb_script_feature_body(mrb_state *mrb, void *userdata);

/* The console feature: ARGV, the standard streams and exit (feature_console.c). */
tb_script_feature_body tb_script_console_define;

#endif
