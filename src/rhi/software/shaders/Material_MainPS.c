/* clang-format off */
/* MainPS of /Engine/Private/Material.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Material_MainPS
#define TB_SOFT_HASH UINT64_C(0xf811c8a934e15a6f)

static const tb_soft_part tb_soft_inputs[] = {
    {"SV_Position", 4, false},
    {"TEXCOORD1", 3, false},
    {"NORMAL", 3, false},
    {"TEXCOORD0", 2, false},
    {"TEXCOORD2", 3, false},
    {"TEXCOORD3", 3, false},
    {"TEXCOORD4", 2, false},
    {"SV_IsFrontFace", 1, true},
};
static const tb_soft_part tb_soft_outputs[] = {
    {"SV_Target0", 4, false},
    {"SV_Target1", 2, false},
    {"SV_Target2", 4, false},
    {"SV_Target3", 4, false},
    {"SV_Target4", 2, false},
};
static const tb_soft_slot tb_soft_slots[] = {
    {false, 1, 176},
    {true, 1, 188},
    {false, 1, 180},
    {false, 1, 184},
    {false, 1, 224},
    {false, 1, 228},
    {false, 1, 236},
};
static void tb_soft_run(const tb_soft_context *context, size_t count,
                        const tb_lanes *in, tb_lanes *out)
{
    (void)context;
    (void)in;
    (void)out;
    const tb_lanes v98 = tb_soft_constant(context, 1, 220);
    const tb_lanes v104 = tb_soft_constant(context, 1, 128);
    const tb_lanes v105 = tb_soft_constant(context, 1, 132);
    const tb_lanes v106 = tb_soft_constant(context, 1, 136);
    const tb_lanes v297 = tb_soft_constant(context, 1, 220);
    const tb_lanes v311 = tb_soft_constant(context, 1, 152);
    const tb_lanes v317 = tb_soft_constant(context, 1, 232);
    const tb_lanes v319 = tb_lanes_and(v317, tb_lanes_bits(0x4u));
    const tb_lanes v320 = tb_lanes_ne_i(v319, tb_lanes_bits(0x0u));
    const tb_lanes v329 = tb_soft_constant(context, 1, 220);
    const tb_lanes v344 = tb_soft_constant(context, 1, 332);
    const tb_lanes v362 = tb_soft_constant(context, 1, 232);
    const tb_lanes v364 = tb_lanes_and(v362, tb_lanes_bits(0x1u));
    const tb_lanes v365 = tb_lanes_ne_i(v364, tb_lanes_bits(0x0u));
    const tb_lanes v373 = tb_soft_constant(context, 1, 232);
    const tb_lanes v375 = tb_lanes_and(v373, tb_lanes_bits(0x2u));
    const tb_lanes v376 = tb_lanes_ne_i(v375, tb_lanes_bits(0x0u));
    const tb_lanes v380 = tb_lanes_and(v376, tb_lanes_bits(0x1u));
    const tb_lanes v394 = tb_soft_constant(context, 1, 220);
    const tb_lanes v575 = tb_soft_constant(context, 1, 148);
    const tb_lanes v584 = tb_soft_constant(context, 1, 144);
    const tb_lanes v594 = tb_soft_constant(context, 1, 208);
    const tb_lanes v601 = tb_soft_constant(context, 1, 220);
    const tb_lanes v618 = tb_soft_constant(context, 1, 220);
    const tb_lanes v624 = tb_soft_constant(context, 1, 192);
    const tb_lanes v625 = tb_soft_constant(context, 1, 196);
    const tb_lanes v626 = tb_soft_constant(context, 1, 200);
    const tb_lanes v691 = tb_soft_constant(context, 1, 156);
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x215 = tb_lanes_bits(0u);
        tb_lanes x216 = tb_lanes_bits(0u);
        tb_lanes x217 = tb_lanes_bits(0u);
        tb_lanes x222 = tb_lanes_bits(0u);
        tb_lanes x223 = tb_lanes_bits(0u);
        tb_lanes x224 = tb_lanes_bits(0u);
        tb_lanes x225 = tb_lanes_bits(0u);
        tb_lanes x641 = tb_lanes_bits(0u);
        tb_lanes x642 = tb_lanes_bits(0u);
        tb_lanes x643 = tb_lanes_bits(0u);
        tb_lanes x644 = tb_lanes_bits(0u);
        tb_lanes x645 = tb_lanes_bits(0u);
        tb_lanes x698 = tb_lanes_bits(0u);
        tb_lanes x699 = tb_lanes_bits(0u);
        tb_lanes x700 = tb_lanes_bits(0u);
        tb_lanes x701 = tb_lanes_bits(0u);
        tb_lanes x702 = tb_lanes_bits(0u);
        const tb_lanes4 v99 = tb_soft_sample(&context->slots[0], &context->slots[1], in[10], in[11], v98);
        const tb_lanes v108 = tb_lanes_mul_f(v99.part[0], v104);
        const tb_lanes v109 = tb_lanes_mul_f(v99.part[1], v105);
        const tb_lanes v110 = tb_lanes_mul_f(v99.part[2], v106);
        const tb_lanes4 v298 = tb_soft_sample(&context->slots[2], &context->slots[1], in[10], in[11], v297);
        const tb_lanes v303 = tb_lanes_mul_f(v298.part[0], tb_lanes_bits(0x40000000u));
        const tb_lanes v304 = tb_lanes_mul_f(v298.part[1], tb_lanes_bits(0x40000000u));
        const tb_lanes v305 = tb_lanes_mul_f(v298.part[2], tb_lanes_bits(0x40000000u));
        const tb_lanes v306 = tb_lanes_sub_f(v303, tb_lanes_bits(0x3f800000u));
        const tb_lanes v307 = tb_lanes_sub_f(v304, tb_lanes_bits(0x3f800000u));
        const tb_lanes v308 = tb_lanes_sub_f(v305, tb_lanes_bits(0x3f800000u));
        x215 = v306;
        x216 = v307;
        x217 = v308;
        const tb_lanes v313 = tb_lanes_mul_f(v306, v311);
        const tb_lanes v314 = tb_lanes_mul_f(v307, v311);
        x215 = v313;
        x216 = v314;
        if (tb_lanes_any(v320))
        {
            const tb_lanes4 v330 = tb_soft_sample(&context->slots[6], &context->slots[1], in[18], in[19], v329);
            const tb_lanes v335 = tb_lanes_mul_f(v330.part[0], tb_lanes_bits(0x40000000u));
            const tb_lanes v336 = tb_lanes_mul_f(v330.part[1], tb_lanes_bits(0x40000000u));
            const tb_lanes v337 = tb_lanes_mul_f(v330.part[2], tb_lanes_bits(0x40000000u));
            const tb_lanes v338 = tb_lanes_sub_f(v335, tb_lanes_bits(0x3f800000u));
            const tb_lanes v339 = tb_lanes_sub_f(v336, tb_lanes_bits(0x3f800000u));
            const tb_lanes v340 = tb_lanes_sub_f(v337, tb_lanes_bits(0x3f800000u));
            const tb_lanes v345 = tb_lanes_mul_f(v338, v344);
            const tb_lanes v346 = tb_lanes_mul_f(v339, v344);
            const tb_lanes v347 = tb_lanes_add_f(v313, v345);
            const tb_lanes v348 = tb_lanes_add_f(v314, v346);
            const tb_lanes v349 = tb_lanes_mul_f(v308, v340);
            x215 = v347;
            x216 = v348;
            x217 = v349;
        }
        const tb_lanes v351 = tb_lanes_mul_f(in[7], in[7]);
        const tb_lanes v352 = tb_lanes_mul_f(in[8], in[8]);
        const tb_lanes v353 = tb_lanes_add_f(v351, v352);
        const tb_lanes v354 = tb_lanes_mul_f(in[9], in[9]);
        const tb_lanes v355 = tb_lanes_add_f(v353, v354);
        const tb_lanes v356 = tb_lanes_rsqrt_f(v355);
        const tb_lanes v357 = tb_lanes_mul_f(in[7], v356);
        const tb_lanes v358 = tb_lanes_mul_f(in[8], v356);
        const tb_lanes v359 = tb_lanes_mul_f(in[9], v356);
        x222 = v357;
        x223 = v358;
        x224 = v359;
        x225 = v365;
        if (tb_lanes_any(v365))
        {
            const tb_lanes v378 = tb_lanes_and(in[20], tb_lanes_bits(0x1u));
            const tb_lanes v381 = tb_lanes_eq_i(v378, v380);
            x225 = v381;
        }
        const tb_lanes v383 = x225;
        const tb_lanes v384 = tb_lanes_neg_f(v357);
        const tb_lanes v385 = tb_lanes_neg_f(v358);
        const tb_lanes v386 = tb_lanes_neg_f(v359);
        const tb_lanes v387 = tb_lanes_select(v383, v384, v357);
        x222 = v387;
        const tb_lanes v388 = tb_lanes_select(v383, v385, v358);
        x223 = v388;
        const tb_lanes v389 = tb_lanes_select(v383, v386, v359);
        x224 = v389;
        const tb_lanes4 v395 = tb_soft_sample(&context->slots[3], &context->slots[1], in[10], in[11], v394);
        const tb_lanes v403 = tb_lanes_max_f(v108, tb_lanes_bits(0x0u));
        const tb_lanes v404 = tb_lanes_min_f(v403, tb_lanes_bits(0x3f800000u));
        const tb_lanes v408 = tb_lanes_max_f(v109, tb_lanes_bits(0x0u));
        const tb_lanes v409 = tb_lanes_min_f(v408, tb_lanes_bits(0x3f800000u));
        const tb_lanes v413 = tb_lanes_max_f(v110, tb_lanes_bits(0x0u));
        const tb_lanes v414 = tb_lanes_min_f(v413, tb_lanes_bits(0x3f800000u));
        const tb_lanes v420 = x222;
        const tb_lanes v421 = x223;
        const tb_lanes v422 = x224;
        const tb_lanes v423 = x215;
        const tb_lanes v424 = x216;
        const tb_lanes v425 = x217;
        const tb_lanes v472 = tb_lanes_ddx_f(in[4]);
        const tb_lanes v473 = tb_lanes_ddx_f(in[5]);
        const tb_lanes v474 = tb_lanes_ddx_f(in[6]);
        const tb_lanes v475 = tb_lanes_ddy_f(in[4]);
        const tb_lanes v476 = tb_lanes_ddy_f(in[5]);
        const tb_lanes v477 = tb_lanes_ddy_f(in[6]);
        const tb_lanes v478 = tb_lanes_ddx_f(in[10]);
        const tb_lanes v479 = tb_lanes_ddx_f(in[11]);
        const tb_lanes v480 = tb_lanes_ddy_f(in[10]);
        const tb_lanes v481 = tb_lanes_ddy_f(in[11]);
        const tb_lanes v482 = tb_lanes_mul_f(v476, v422);
        const tb_lanes v483 = tb_lanes_mul_f(v477, v421);
        const tb_lanes v484 = tb_lanes_sub_f(v482, v483);
        const tb_lanes v485 = tb_lanes_mul_f(v477, v420);
        const tb_lanes v486 = tb_lanes_mul_f(v475, v422);
        const tb_lanes v487 = tb_lanes_sub_f(v485, v486);
        const tb_lanes v488 = tb_lanes_mul_f(v475, v421);
        const tb_lanes v489 = tb_lanes_mul_f(v476, v420);
        const tb_lanes v490 = tb_lanes_sub_f(v488, v489);
        const tb_lanes v491 = tb_lanes_mul_f(v421, v474);
        const tb_lanes v492 = tb_lanes_mul_f(v422, v473);
        const tb_lanes v493 = tb_lanes_sub_f(v491, v492);
        const tb_lanes v494 = tb_lanes_mul_f(v422, v472);
        const tb_lanes v495 = tb_lanes_mul_f(v420, v474);
        const tb_lanes v496 = tb_lanes_sub_f(v494, v495);
        const tb_lanes v497 = tb_lanes_mul_f(v420, v473);
        const tb_lanes v498 = tb_lanes_mul_f(v421, v472);
        const tb_lanes v499 = tb_lanes_sub_f(v497, v498);
        const tb_lanes v500 = tb_lanes_mul_f(v484, v478);
        const tb_lanes v501 = tb_lanes_mul_f(v487, v478);
        const tb_lanes v502 = tb_lanes_mul_f(v490, v478);
        const tb_lanes v503 = tb_lanes_mul_f(v493, v480);
        const tb_lanes v504 = tb_lanes_mul_f(v496, v480);
        const tb_lanes v505 = tb_lanes_mul_f(v499, v480);
        const tb_lanes v506 = tb_lanes_add_f(v500, v503);
        const tb_lanes v507 = tb_lanes_add_f(v501, v504);
        const tb_lanes v508 = tb_lanes_add_f(v502, v505);
        const tb_lanes v509 = tb_lanes_mul_f(v484, v479);
        const tb_lanes v510 = tb_lanes_mul_f(v487, v479);
        const tb_lanes v511 = tb_lanes_mul_f(v490, v479);
        const tb_lanes v512 = tb_lanes_mul_f(v493, v481);
        const tb_lanes v513 = tb_lanes_mul_f(v496, v481);
        const tb_lanes v514 = tb_lanes_mul_f(v499, v481);
        const tb_lanes v515 = tb_lanes_add_f(v509, v512);
        const tb_lanes v516 = tb_lanes_add_f(v510, v513);
        const tb_lanes v517 = tb_lanes_add_f(v511, v514);
        const tb_lanes v518 = tb_lanes_mul_f(v506, v506);
        const tb_lanes v519 = tb_lanes_mul_f(v507, v507);
        const tb_lanes v520 = tb_lanes_add_f(v518, v519);
        const tb_lanes v521 = tb_lanes_mul_f(v508, v508);
        const tb_lanes v522 = tb_lanes_add_f(v520, v521);
        const tb_lanes v523 = tb_lanes_mul_f(v515, v515);
        const tb_lanes v524 = tb_lanes_mul_f(v516, v516);
        const tb_lanes v525 = tb_lanes_add_f(v523, v524);
        const tb_lanes v526 = tb_lanes_mul_f(v517, v517);
        const tb_lanes v527 = tb_lanes_add_f(v525, v526);
        const tb_lanes v528 = tb_lanes_max_f(v522, v527);
        const tb_lanes v529 = tb_lanes_mul_f(v473, v477);
        const tb_lanes v530 = tb_lanes_mul_f(v474, v476);
        const tb_lanes v531 = tb_lanes_sub_f(v529, v530);
        const tb_lanes v532 = tb_lanes_mul_f(v474, v475);
        const tb_lanes v533 = tb_lanes_mul_f(v472, v477);
        const tb_lanes v534 = tb_lanes_sub_f(v532, v533);
        const tb_lanes v535 = tb_lanes_mul_f(v472, v476);
        const tb_lanes v536 = tb_lanes_mul_f(v473, v475);
        const tb_lanes v537 = tb_lanes_sub_f(v535, v536);
        const tb_lanes v538 = tb_lanes_mul_f(v531, v420);
        const tb_lanes v539 = tb_lanes_mul_f(v534, v421);
        const tb_lanes v540 = tb_lanes_add_f(v538, v539);
        const tb_lanes v541 = tb_lanes_mul_f(v537, v422);
        const tb_lanes v542 = tb_lanes_add_f(v540, v541);
        const tb_lanes v543 = tb_lanes_lt_f(v542, tb_lanes_bits(0x0u));
        const tb_lanes v544 = tb_lanes_select(v543, tb_lanes_bits(0xbf800000u), tb_lanes_bits(0x3f800000u));
        const tb_lanes v545 = tb_lanes_max_f(v528, tb_lanes_bits(0x1e3ce508u));
        const tb_lanes v546 = tb_lanes_rsqrt_f(v545);
        const tb_lanes v547 = tb_lanes_mul_f(v546, v544);
        const tb_lanes v548 = tb_lanes_mul_f(v423, v547);
        const tb_lanes v549 = tb_lanes_mul_f(v506, v548);
        const tb_lanes v550 = tb_lanes_mul_f(v507, v548);
        const tb_lanes v551 = tb_lanes_mul_f(v508, v548);
        const tb_lanes v552 = tb_lanes_mul_f(v424, v547);
        const tb_lanes v553 = tb_lanes_mul_f(v515, v552);
        const tb_lanes v554 = tb_lanes_mul_f(v516, v552);
        const tb_lanes v555 = tb_lanes_mul_f(v517, v552);
        const tb_lanes v556 = tb_lanes_sub_f(v549, v553);
        const tb_lanes v557 = tb_lanes_sub_f(v550, v554);
        const tb_lanes v558 = tb_lanes_sub_f(v551, v555);
        const tb_lanes v559 = tb_lanes_mul_f(v420, v425);
        const tb_lanes v560 = tb_lanes_mul_f(v421, v425);
        const tb_lanes v561 = tb_lanes_mul_f(v422, v425);
        const tb_lanes v562 = tb_lanes_add_f(v556, v559);
        const tb_lanes v563 = tb_lanes_add_f(v557, v560);
        const tb_lanes v564 = tb_lanes_add_f(v558, v561);
        const tb_lanes v565 = tb_lanes_mul_f(v562, v562);
        const tb_lanes v566 = tb_lanes_mul_f(v563, v563);
        const tb_lanes v567 = tb_lanes_add_f(v565, v566);
        const tb_lanes v568 = tb_lanes_mul_f(v564, v564);
        const tb_lanes v569 = tb_lanes_add_f(v567, v568);
        const tb_lanes v570 = tb_lanes_rsqrt_f(v569);
        const tb_lanes v571 = tb_lanes_mul_f(v562, v570);
        const tb_lanes v572 = tb_lanes_mul_f(v563, v570);
        const tb_lanes v573 = tb_lanes_mul_f(v564, v570);
        const tb_lanes v578 = tb_lanes_mul_f(v395.part[2], v575);
        const tb_lanes v582 = tb_lanes_max_f(v578, tb_lanes_bits(0x0u));
        const tb_lanes v583 = tb_lanes_min_f(v582, tb_lanes_bits(0x3f800000u));
        const tb_lanes v588 = tb_lanes_mul_f(v395.part[1], v584);
        const tb_lanes v592 = tb_lanes_max_f(v588, tb_lanes_bits(0x0u));
        const tb_lanes v593 = tb_lanes_min_f(v592, tb_lanes_bits(0x3f800000u));
        const tb_lanes4 v602 = tb_soft_sample(&context->slots[4], &context->slots[1], in[10], in[11], v601);
        const tb_lanes v607 = tb_lanes_sub_f(v602.part[0], tb_lanes_bits(0x3f800000u));
        const tb_lanes v608 = tb_lanes_mul_f(v594, v607);
        const tb_lanes v609 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v608);
        const tb_lanes v613 = tb_lanes_max_f(v609, tb_lanes_bits(0x0u));
        const tb_lanes v614 = tb_lanes_min_f(v613, tb_lanes_bits(0x3f800000u));
        const tb_lanes4 v619 = tb_soft_sample(&context->slots[5], &context->slots[1], in[10], in[11], v618);
        const tb_lanes v628 = tb_lanes_mul_f(v619.part[0], v624);
        const tb_lanes v629 = tb_lanes_mul_f(v619.part[1], v625);
        const tb_lanes v630 = tb_lanes_mul_f(v619.part[2], v626);
        x645 = tb_lanes_bits(0u);
        const tb_lanes v654 = tb_lanes_abs_f(v571);
        const tb_lanes v655 = tb_lanes_abs_f(v572);
        const tb_lanes v656 = tb_lanes_add_f(v654, v655);
        const tb_lanes v657 = tb_lanes_abs_f(v573);
        const tb_lanes v658 = tb_lanes_add_f(v656, v657);
        const tb_lanes v659 = tb_lanes_div_f(v571, v658);
        const tb_lanes v660 = tb_lanes_div_f(v572, v658);
        const tb_lanes v661 = tb_lanes_le_f(tb_lanes_bits(0x0u), v573);
        const tb_lanes v662 = x643;
        const tb_lanes v663 = tb_lanes_select(v661, v659, v662);
        x643 = v663;
        const tb_lanes v664 = x644;
        const tb_lanes v665 = tb_lanes_select(v661, v660, v664);
        x644 = v665;
        x645 = tb_lanes_or(x645, v661);
        const tb_lanes v667 = tb_lanes_not(x645);
        if (tb_lanes_any(v667))
        {
            const tb_lanes v668 = tb_lanes_le_f(tb_lanes_bits(0x0u), v659);
            const tb_lanes v669 = tb_lanes_select(v668, tb_lanes_bits(0x3f800000u), tb_lanes_bits(0xbf800000u));
            const tb_lanes v670 = tb_lanes_le_f(tb_lanes_bits(0x0u), v660);
            const tb_lanes v671 = tb_lanes_select(v670, tb_lanes_bits(0x3f800000u), tb_lanes_bits(0xbf800000u));
            const tb_lanes v672 = x641;
            const tb_lanes v673 = tb_lanes_select(v667, v669, v672);
            x641 = v673;
            const tb_lanes v674 = x642;
            const tb_lanes v675 = tb_lanes_select(v667, v671, v674);
            x642 = v675;
            const tb_lanes v676 = tb_lanes_abs_f(v660);
            const tb_lanes v677 = tb_lanes_abs_f(v659);
            const tb_lanes v678 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v676);
            const tb_lanes v679 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v677);
            const tb_lanes v680 = tb_lanes_mul_f(v678, v673);
            const tb_lanes v681 = tb_lanes_mul_f(v679, v675);
            const tb_lanes v682 = x643;
            const tb_lanes v683 = tb_lanes_select(v667, v680, v682);
            x643 = v683;
            const tb_lanes v684 = x644;
            const tb_lanes v685 = tb_lanes_select(v667, v681, v684);
            x644 = v685;
            x645 = tb_lanes_or(x645, v667);
        }
        const tb_lanes v686 = x643;
        const tb_lanes v687 = x644;
        x702 = tb_lanes_bits(0u);
        const tb_lanes v710 = tb_lanes_le_f(in[17], tb_lanes_bits(0x0u));
        const tb_lanes v711 = x700;
        const tb_lanes v712 = tb_lanes_select(v710, tb_lanes_bits(0x40000000u), v711);
        x700 = v712;
        const tb_lanes v713 = x701;
        const tb_lanes v714 = tb_lanes_select(v710, tb_lanes_bits(0x40000000u), v713);
        x701 = v714;
        x702 = tb_lanes_or(x702, v710);
        const tb_lanes v716 = tb_lanes_not(x702);
        if (tb_lanes_any(v716))
        {
            const tb_lanes v717 = tb_lanes_div_f(in[15], in[17]);
            const tb_lanes v718 = tb_lanes_div_f(in[16], in[17]);
            const tb_lanes v719 = tb_lanes_div_f(in[12], in[14]);
            const tb_lanes v720 = tb_lanes_div_f(in[13], in[14]);
            const tb_lanes v721 = tb_lanes_sub_f(v717, v719);
            const tb_lanes v722 = tb_lanes_sub_f(v718, v720);
            const tb_lanes v723 = x698;
            const tb_lanes v724 = tb_lanes_select(v716, v721, v723);
            x698 = v724;
            const tb_lanes v725 = x699;
            const tb_lanes v726 = tb_lanes_select(v716, v722, v725);
            x699 = v726;
            const tb_lanes v727 = tb_lanes_mul_f(v724, tb_lanes_bits(0x3f000000u));
            const tb_lanes v728 = tb_lanes_mul_f(v726, tb_lanes_bits(0xbf000000u));
            const tb_lanes v730 = tb_lanes_max_f(v727, tb_lanes_bits(0xc0000000u));
            const tb_lanes v731 = tb_lanes_min_f(v730, tb_lanes_bits(0x40000000u));
            const tb_lanes v733 = tb_lanes_max_f(v728, tb_lanes_bits(0xc0000000u));
            const tb_lanes v734 = tb_lanes_min_f(v733, tb_lanes_bits(0x40000000u));
            const tb_lanes v735 = x700;
            const tb_lanes v736 = tb_lanes_select(v716, v731, v735);
            x700 = v736;
            const tb_lanes v737 = x701;
            const tb_lanes v738 = tb_lanes_select(v716, v734, v737);
            x701 = v738;
            x702 = tb_lanes_or(x702, v716);
        }
        const tb_lanes v739 = x700;
        const tb_lanes v740 = x701;
        out[0] = v404;
        out[1] = v409;
        out[2] = v414;
        out[3] = tb_lanes_bits(0x3f800000u);
        out[4] = v686;
        out[5] = v687;
        out[6] = v583;
        out[7] = v593;
        out[8] = v614;
        out[9] = v691;
        out[10] = v628;
        out[11] = v629;
        out[12] = v630;
        out[13] = tb_lanes_bits(0x3f800000u);
        out[14] = v739;
        out[15] = v740;
        in += 21;
        out += 16;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 8, tb_soft_outputs, 5,
    tb_soft_slots, 7, 21, 16, true, false};
/* coverage-on */
