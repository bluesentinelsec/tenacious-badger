/** @file layers_bench.h
 * @brief The parts of the `layers` benchmark that are in files of their own.
 */
#ifndef TB_BENCH_LAYERS_H
#define TB_BENCH_LAYERS_H

#include "tb_bench.h"

/**
 * @brief Sprites drawn through the canvas beside the same quads given to
 * the RHI by hand, on the null backend (benchmarks/render/canvas_bench.c).
 * @param bench The run; required non-null. Its module is `layers`.
 */
void tb_bench_layers_canvas(tb_bench *bench);

#endif
