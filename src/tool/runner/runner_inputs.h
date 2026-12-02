/* What badger build gives the generic tool runner (runner.c): a C source,
 * runner_inputs.c, generated for each project, that defines these. */
#ifndef TB_RUNNER_INPUTS_H
#define TB_RUNNER_INPUTS_H

#include <stddef.h>
#include <stdint.h>

/* The program's name: the project's binary, such as "Weather-Report". */
extern const char tb_runner_name[];
/* The features the project declares, which the runtime was built with; a
 * NULL after the last. */
extern const char *const tb_runner_features[];
/* Names in tb_runner_features, the NULL not counted. */
extern const size_t tb_runner_feature_count;
/* The package's file beside the program, such as "Weather-Report.bpk";
 * "" when the package is compiled in. */
extern const char tb_runner_package_file[];
/* The package compiled in, and its bytes; 0 when it is in a file. */
extern const uint8_t tb_runner_package[];
extern const size_t tb_runner_package_size;

#endif
