/* clang-format off */
/* MainVS of /Engine/Private/Material.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Material_MainVS
#define TB_SOFT_HASH UINT64_C(0xa5d09877e0cc8341)

static const tb_soft_part tb_soft_inputs[] = {
    {"POSITION", 3, false},
    {"NORMAL", 3, false},
    {"TEXCOORD0", 2, false},
    {"PREVIOUS", 3, false},
    {"SV_InstanceID", 1, true},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Position", 4, false},
    {"TEXCOORD1", 3, false},
    {"NORMAL", 3, false},
    {"TEXCOORD0", 2, false},
    {"TEXCOORD2", 3, false},
    {"TEXCOORD3", 3, false},
    {"TEXCOORD4", 2, false},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 1, 288},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v123 = tb_soft_constant(context, 1, 292);
    const tb_lanes v270 = tb_soft_constant(context, 1, 0);
    const tb_lanes v271 = tb_soft_constant(context, 1, 16);
    const tb_lanes v272 = tb_soft_constant(context, 1, 32);
    const tb_lanes v273 = tb_soft_constant(context, 1, 48);
    const tb_lanes v274 = tb_soft_constant(context, 1, 4);
    const tb_lanes v275 = tb_soft_constant(context, 1, 20);
    const tb_lanes v276 = tb_soft_constant(context, 1, 36);
    const tb_lanes v277 = tb_soft_constant(context, 1, 52);
    const tb_lanes v278 = tb_soft_constant(context, 1, 8);
    const tb_lanes v279 = tb_soft_constant(context, 1, 24);
    const tb_lanes v280 = tb_soft_constant(context, 1, 40);
    const tb_lanes v281 = tb_soft_constant(context, 1, 56);
    const tb_lanes v282 = tb_soft_constant(context, 1, 12);
    const tb_lanes v283 = tb_soft_constant(context, 1, 28);
    const tb_lanes v284 = tb_soft_constant(context, 1, 44);
    const tb_lanes v285 = tb_soft_constant(context, 1, 60);
    const tb_lanes v291 = tb_lanes_mul_f(v273, tb_lanes_bits(0x3f800000u));
    const tb_lanes v298 = tb_lanes_mul_f(v277, tb_lanes_bits(0x3f800000u));
    const tb_lanes v305 = tb_lanes_mul_f(v281, tb_lanes_bits(0x3f800000u));
    const tb_lanes v312 = tb_lanes_mul_f(v285, tb_lanes_bits(0x3f800000u));
    const tb_lanes v358 = tb_soft_constant(context, 1, 232);
    const tb_lanes v360 = tb_lanes_and(v358, tb_lanes_bits(0x2u));
    const tb_lanes v361 = tb_lanes_ne_i(v360, tb_lanes_bits(0x0u));
    const tb_lanes v368 = tb_soft_constant(context, 1, 160);
    const tb_lanes v369 = tb_soft_constant(context, 1, 164);
    const tb_lanes v376 = tb_soft_constant(context, 1, 168);
    const tb_lanes v377 = tb_soft_constant(context, 1, 172);
    const tb_lanes v380 = tb_soft_constant(context, 1, 272);
    const tb_lanes v381 = tb_soft_constant(context, 1, 276);
    const tb_lanes v388 = tb_soft_constant(context, 1, 280);
    const tb_lanes v389 = tb_soft_constant(context, 1, 284);
    const tb_lanes v436 = tb_soft_constant(context, 1, 64);
    const tb_lanes v437 = tb_soft_constant(context, 1, 80);
    const tb_lanes v438 = tb_soft_constant(context, 1, 96);
    const tb_lanes v439 = tb_soft_constant(context, 1, 112);
    const tb_lanes v440 = tb_soft_constant(context, 1, 68);
    const tb_lanes v441 = tb_soft_constant(context, 1, 84);
    const tb_lanes v442 = tb_soft_constant(context, 1, 100);
    const tb_lanes v443 = tb_soft_constant(context, 1, 116);
    const tb_lanes v448 = tb_soft_constant(context, 1, 76);
    const tb_lanes v449 = tb_soft_constant(context, 1, 92);
    const tb_lanes v450 = tb_soft_constant(context, 1, 108);
    const tb_lanes v451 = tb_soft_constant(context, 1, 124);
    const tb_lanes v457 = tb_lanes_mul_f(v439, tb_lanes_bits(0x3f800000u));
    const tb_lanes v464 = tb_lanes_mul_f(v443, tb_lanes_bits(0x3f800000u));
    const tb_lanes v478 = tb_lanes_mul_f(v451, tb_lanes_bits(0x3f800000u));
    const tb_lanes v481 = tb_soft_constant(context, 1, 212);
    const tb_lanes v482 = tb_soft_constant(context, 1, 216);
    for (size_t at = 0; at < count; at++)
    {
        const tb_lanes v184 = tb_lanes_mul_i(in[11], tb_lanes_bits(0x4u));
        const tb_lanes v185 = tb_lanes_add_i(v123, v184);
        const tb_lanes4 v186 = tb_soft_load(&context->slots[0], v185);
        const tb_lanes4 v191 = tb_soft_load(&context->slots[0], v186.part[0]);
        const tb_lanes v196 = tb_lanes_add_i(v186.part[0], tb_lanes_bits(0x10u));
        const tb_lanes4 v197 = tb_soft_load(&context->slots[0], v196);
        const tb_lanes v202 = tb_lanes_add_i(v186.part[0], tb_lanes_bits(0x20u));
        const tb_lanes4 v203 = tb_soft_load(&context->slots[0], v202);
        const tb_lanes v208 = tb_lanes_add_i(v186.part[0], tb_lanes_bits(0x30u));
        const tb_lanes4 v209 = tb_soft_load(&context->slots[0], v208);
        const tb_lanes v214 = tb_lanes_add_i(v186.part[0], tb_lanes_bits(0x40u));
        const tb_lanes4 v215 = tb_soft_load(&context->slots[0], v214);
        const tb_lanes v220 = tb_lanes_add_i(v186.part[0], tb_lanes_bits(0x50u));
        const tb_lanes4 v221 = tb_soft_load(&context->slots[0], v220);
        const tb_lanes v249 = tb_lanes_mul_f(v191.part[0], in[0]);
        const tb_lanes v250 = tb_lanes_mul_f(v191.part[1], in[1]);
        const tb_lanes v251 = tb_lanes_add_f(v249, v250);
        const tb_lanes v252 = tb_lanes_mul_f(v191.part[2], in[2]);
        const tb_lanes v253 = tb_lanes_add_f(v251, v252);
        const tb_lanes v254 = tb_lanes_mul_f(v191.part[3], tb_lanes_bits(0x3f800000u));
        const tb_lanes v255 = tb_lanes_add_f(v253, v254);
        const tb_lanes v256 = tb_lanes_mul_f(v197.part[0], in[0]);
        const tb_lanes v257 = tb_lanes_mul_f(v197.part[1], in[1]);
        const tb_lanes v258 = tb_lanes_add_f(v256, v257);
        const tb_lanes v259 = tb_lanes_mul_f(v197.part[2], in[2]);
        const tb_lanes v260 = tb_lanes_add_f(v258, v259);
        const tb_lanes v261 = tb_lanes_mul_f(v197.part[3], tb_lanes_bits(0x3f800000u));
        const tb_lanes v262 = tb_lanes_add_f(v260, v261);
        const tb_lanes v263 = tb_lanes_mul_f(v203.part[0], in[0]);
        const tb_lanes v264 = tb_lanes_mul_f(v203.part[1], in[1]);
        const tb_lanes v265 = tb_lanes_add_f(v263, v264);
        const tb_lanes v266 = tb_lanes_mul_f(v203.part[2], in[2]);
        const tb_lanes v267 = tb_lanes_add_f(v265, v266);
        const tb_lanes v268 = tb_lanes_mul_f(v203.part[3], tb_lanes_bits(0x3f800000u));
        const tb_lanes v269 = tb_lanes_add_f(v267, v268);
        const tb_lanes v286 = tb_lanes_mul_f(v270, v255);
        const tb_lanes v287 = tb_lanes_mul_f(v271, v262);
        const tb_lanes v288 = tb_lanes_add_f(v286, v287);
        const tb_lanes v289 = tb_lanes_mul_f(v272, v269);
        const tb_lanes v290 = tb_lanes_add_f(v288, v289);
        const tb_lanes v292 = tb_lanes_add_f(v290, v291);
        const tb_lanes v293 = tb_lanes_mul_f(v274, v255);
        const tb_lanes v294 = tb_lanes_mul_f(v275, v262);
        const tb_lanes v295 = tb_lanes_add_f(v293, v294);
        const tb_lanes v296 = tb_lanes_mul_f(v276, v269);
        const tb_lanes v297 = tb_lanes_add_f(v295, v296);
        const tb_lanes v299 = tb_lanes_add_f(v297, v298);
        const tb_lanes v300 = tb_lanes_mul_f(v278, v255);
        const tb_lanes v301 = tb_lanes_mul_f(v279, v262);
        const tb_lanes v302 = tb_lanes_add_f(v300, v301);
        const tb_lanes v303 = tb_lanes_mul_f(v280, v269);
        const tb_lanes v304 = tb_lanes_add_f(v302, v303);
        const tb_lanes v306 = tb_lanes_add_f(v304, v305);
        const tb_lanes v307 = tb_lanes_mul_f(v282, v255);
        const tb_lanes v308 = tb_lanes_mul_f(v283, v262);
        const tb_lanes v309 = tb_lanes_add_f(v307, v308);
        const tb_lanes v310 = tb_lanes_mul_f(v284, v269);
        const tb_lanes v311 = tb_lanes_add_f(v309, v310);
        const tb_lanes v313 = tb_lanes_add_f(v311, v312);
        const tb_lanes v314 = tb_lanes_mul_f(v197.part[1], v203.part[2]);
        const tb_lanes v315 = tb_lanes_mul_f(v197.part[2], v203.part[1]);
        const tb_lanes v316 = tb_lanes_sub_f(v314, v315);
        const tb_lanes v317 = tb_lanes_mul_f(v197.part[2], v203.part[0]);
        const tb_lanes v318 = tb_lanes_mul_f(v197.part[0], v203.part[2]);
        const tb_lanes v319 = tb_lanes_sub_f(v317, v318);
        const tb_lanes v320 = tb_lanes_mul_f(v197.part[0], v203.part[1]);
        const tb_lanes v321 = tb_lanes_mul_f(v197.part[1], v203.part[0]);
        const tb_lanes v322 = tb_lanes_sub_f(v320, v321);
        const tb_lanes v323 = tb_lanes_mul_f(v316, in[3]);
        const tb_lanes v324 = tb_lanes_mul_f(v319, in[4]);
        const tb_lanes v325 = tb_lanes_add_f(v323, v324);
        const tb_lanes v326 = tb_lanes_mul_f(v322, in[5]);
        const tb_lanes v327 = tb_lanes_add_f(v325, v326);
        const tb_lanes v328 = tb_lanes_mul_f(v203.part[1], v191.part[2]);
        const tb_lanes v329 = tb_lanes_mul_f(v203.part[2], v191.part[1]);
        const tb_lanes v330 = tb_lanes_sub_f(v328, v329);
        const tb_lanes v331 = tb_lanes_mul_f(v203.part[2], v191.part[0]);
        const tb_lanes v332 = tb_lanes_mul_f(v203.part[0], v191.part[2]);
        const tb_lanes v333 = tb_lanes_sub_f(v331, v332);
        const tb_lanes v334 = tb_lanes_mul_f(v203.part[0], v191.part[1]);
        const tb_lanes v335 = tb_lanes_mul_f(v203.part[1], v191.part[0]);
        const tb_lanes v336 = tb_lanes_sub_f(v334, v335);
        const tb_lanes v337 = tb_lanes_mul_f(v330, in[3]);
        const tb_lanes v338 = tb_lanes_mul_f(v333, in[4]);
        const tb_lanes v339 = tb_lanes_add_f(v337, v338);
        const tb_lanes v340 = tb_lanes_mul_f(v336, in[5]);
        const tb_lanes v341 = tb_lanes_add_f(v339, v340);
        const tb_lanes v342 = tb_lanes_mul_f(v191.part[1], v197.part[2]);
        const tb_lanes v343 = tb_lanes_mul_f(v191.part[2], v197.part[1]);
        const tb_lanes v344 = tb_lanes_sub_f(v342, v343);
        const tb_lanes v345 = tb_lanes_mul_f(v191.part[2], v197.part[0]);
        const tb_lanes v346 = tb_lanes_mul_f(v191.part[0], v197.part[2]);
        const tb_lanes v347 = tb_lanes_sub_f(v345, v346);
        const tb_lanes v348 = tb_lanes_mul_f(v191.part[0], v197.part[1]);
        const tb_lanes v349 = tb_lanes_mul_f(v191.part[1], v197.part[0]);
        const tb_lanes v350 = tb_lanes_sub_f(v348, v349);
        const tb_lanes v351 = tb_lanes_mul_f(v344, in[3]);
        const tb_lanes v352 = tb_lanes_mul_f(v347, in[4]);
        const tb_lanes v353 = tb_lanes_add_f(v351, v352);
        const tb_lanes v354 = tb_lanes_mul_f(v350, in[5]);
        const tb_lanes v355 = tb_lanes_add_f(v353, v354);
        const tb_lanes v362 = tb_lanes_neg_f(v327);
        const tb_lanes v363 = tb_lanes_neg_f(v341);
        const tb_lanes v364 = tb_lanes_neg_f(v355);
        const tb_lanes v365 = tb_lanes_select(v361, v362, v327);
        const tb_lanes v366 = tb_lanes_select(v361, v363, v341);
        const tb_lanes v367 = tb_lanes_select(v361, v364, v355);
        const tb_lanes v372 = tb_lanes_mul_f(in[6], v368);
        const tb_lanes v373 = tb_lanes_mul_f(in[7], v369);
        const tb_lanes v378 = tb_lanes_add_f(v372, v376);
        const tb_lanes v379 = tb_lanes_add_f(v373, v377);
        const tb_lanes v384 = tb_lanes_mul_f(in[6], v380);
        const tb_lanes v385 = tb_lanes_mul_f(in[7], v381);
        const tb_lanes v390 = tb_lanes_add_f(v384, v388);
        const tb_lanes v391 = tb_lanes_add_f(v385, v389);
        const tb_lanes v415 = tb_lanes_mul_f(v209.part[0], in[8]);
        const tb_lanes v416 = tb_lanes_mul_f(v209.part[1], in[9]);
        const tb_lanes v417 = tb_lanes_add_f(v415, v416);
        const tb_lanes v418 = tb_lanes_mul_f(v209.part[2], in[10]);
        const tb_lanes v419 = tb_lanes_add_f(v417, v418);
        const tb_lanes v420 = tb_lanes_mul_f(v209.part[3], tb_lanes_bits(0x3f800000u));
        const tb_lanes v421 = tb_lanes_add_f(v419, v420);
        const tb_lanes v422 = tb_lanes_mul_f(v215.part[0], in[8]);
        const tb_lanes v423 = tb_lanes_mul_f(v215.part[1], in[9]);
        const tb_lanes v424 = tb_lanes_add_f(v422, v423);
        const tb_lanes v425 = tb_lanes_mul_f(v215.part[2], in[10]);
        const tb_lanes v426 = tb_lanes_add_f(v424, v425);
        const tb_lanes v427 = tb_lanes_mul_f(v215.part[3], tb_lanes_bits(0x3f800000u));
        const tb_lanes v428 = tb_lanes_add_f(v426, v427);
        const tb_lanes v429 = tb_lanes_mul_f(v221.part[0], in[8]);
        const tb_lanes v430 = tb_lanes_mul_f(v221.part[1], in[9]);
        const tb_lanes v431 = tb_lanes_add_f(v429, v430);
        const tb_lanes v432 = tb_lanes_mul_f(v221.part[2], in[10]);
        const tb_lanes v433 = tb_lanes_add_f(v431, v432);
        const tb_lanes v434 = tb_lanes_mul_f(v221.part[3], tb_lanes_bits(0x3f800000u));
        const tb_lanes v435 = tb_lanes_add_f(v433, v434);
        const tb_lanes v452 = tb_lanes_mul_f(v436, v421);
        const tb_lanes v453 = tb_lanes_mul_f(v437, v428);
        const tb_lanes v454 = tb_lanes_add_f(v452, v453);
        const tb_lanes v455 = tb_lanes_mul_f(v438, v435);
        const tb_lanes v456 = tb_lanes_add_f(v454, v455);
        const tb_lanes v458 = tb_lanes_add_f(v456, v457);
        const tb_lanes v459 = tb_lanes_mul_f(v440, v421);
        const tb_lanes v460 = tb_lanes_mul_f(v441, v428);
        const tb_lanes v461 = tb_lanes_add_f(v459, v460);
        const tb_lanes v462 = tb_lanes_mul_f(v442, v435);
        const tb_lanes v463 = tb_lanes_add_f(v461, v462);
        const tb_lanes v465 = tb_lanes_add_f(v463, v464);
        const tb_lanes v473 = tb_lanes_mul_f(v448, v421);
        const tb_lanes v474 = tb_lanes_mul_f(v449, v428);
        const tb_lanes v475 = tb_lanes_add_f(v473, v474);
        const tb_lanes v476 = tb_lanes_mul_f(v450, v435);
        const tb_lanes v477 = tb_lanes_add_f(v475, v476);
        const tb_lanes v479 = tb_lanes_add_f(v477, v478);
        const tb_lanes v484 = tb_lanes_mul_f(v481, v313);
        const tb_lanes v485 = tb_lanes_mul_f(v482, v313);
        const tb_lanes v486 = tb_lanes_sub_f(v292, v484);
        const tb_lanes v487 = tb_lanes_sub_f(v299, v485);
        out[0] = v292;
        out[1] = v299;
        out[2] = v306;
        out[3] = v313;
        out[4] = v255;
        out[5] = v262;
        out[6] = v269;
        out[7] = v365;
        out[8] = v366;
        out[9] = v367;
        out[10] = v378;
        out[11] = v379;
        out[12] = v486;
        out[13] = v487;
        out[14] = v313;
        out[15] = v458;
        out[16] = v465;
        out[17] = v479;
        out[18] = v390;
        out[19] = v391;
        in += 12;
        out += 20;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 5, tb_soft_outputs, 7,
    tb_soft_slots, 1, 12, 20, false, false};
/* coverage-on */
