/* A model for the tests of drawing models: a red square its node places and a
 * green one a joint places, both a unit from middle to edge, and a clip "go"
 * that takes the green one away. */
#ifndef TB_RENDER_MODEL_SAMPLE_H
#define TB_RENDER_MODEL_SAMPLE_H

#include "badger/model.h"

/* Where the squares' middles are across. */
#define RENDER_MODEL_SAMPLE_X 0.7f
/* Seconds into "go" at which the green square has left the view. */
#define RENDER_MODEL_SAMPLE_GONE 1.0f

/* Read the sample; the caller destroys it. */
tb_model *render_model_sample(void);

#endif
