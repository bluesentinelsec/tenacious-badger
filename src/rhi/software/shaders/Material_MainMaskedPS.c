/* clang-format off */
/* MainMaskedPS of /Engine/Private/Material.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Material_MainMaskedPS
#define TB_SOFT_HASH UINT64_C(0x5a078e2cde91eb1d)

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
    const tb_lanes v106 = tb_soft_constant(context, 1, 220);
    const tb_lanes v112 = tb_soft_constant(context, 1, 128);
    const tb_lanes v113 = tb_soft_constant(context, 1, 132);
    const tb_lanes v114 = tb_soft_constant(context, 1, 136);
    const tb_lanes v115 = tb_soft_constant(context, 1, 140);
    const tb_lanes v123 = tb_soft_constant(context, 1, 204);
    const tb_lanes v128 = tb_soft_constant(context, 1, 232);
    const tb_lanes v130 = tb_lanes_and(v128, tb_lanes_bits(0x1u));
    const tb_lanes v131 = tb_lanes_eq_i(v130, tb_lanes_bits(0x0u));
    const tb_lanes v143 = tb_soft_constant(context, 1, 232);
    const tb_lanes v145 = tb_lanes_and(v143, tb_lanes_bits(0x2u));
    const tb_lanes v146 = tb_lanes_ne_i(v145, tb_lanes_bits(0x0u));
    const tb_lanes v348 = tb_soft_constant(context, 1, 220);
    const tb_lanes v362 = tb_soft_constant(context, 1, 152);
    const tb_lanes v368 = tb_soft_constant(context, 1, 232);
    const tb_lanes v370 = tb_lanes_and(v368, tb_lanes_bits(0x4u));
    const tb_lanes v371 = tb_lanes_ne_i(v370, tb_lanes_bits(0x0u));
    const tb_lanes v380 = tb_soft_constant(context, 1, 220);
    const tb_lanes v395 = tb_soft_constant(context, 1, 332);
    const tb_lanes v413 = tb_soft_constant(context, 1, 232);
    const tb_lanes v415 = tb_lanes_and(v413, tb_lanes_bits(0x1u));
    const tb_lanes v416 = tb_lanes_ne_i(v415, tb_lanes_bits(0x0u));
    const tb_lanes v424 = tb_soft_constant(context, 1, 232);
    const tb_lanes v426 = tb_lanes_and(v424, tb_lanes_bits(0x2u));
    const tb_lanes v427 = tb_lanes_ne_i(v426, tb_lanes_bits(0x0u));
    const tb_lanes v431 = tb_lanes_and(v427, tb_lanes_bits(0x1u));
    const tb_lanes v445 = tb_soft_constant(context, 1, 220);
    const tb_lanes v622 = tb_soft_constant(context, 1, 148);
    const tb_lanes v630 = tb_soft_constant(context, 1, 144);
    const tb_lanes v639 = tb_soft_constant(context, 1, 208);
    const tb_lanes v646 = tb_soft_constant(context, 1, 220);
    const tb_lanes v662 = tb_soft_constant(context, 1, 220);
    const tb_lanes v668 = tb_soft_constant(context, 1, 192);
    const tb_lanes v669 = tb_soft_constant(context, 1, 196);
    const tb_lanes v670 = tb_soft_constant(context, 1, 200);
    const tb_lanes v735 = tb_soft_constant(context, 1, 156);
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x0 = tb_lanes_bits(0u);
        tb_lanes x47 = tb_lanes_bits(0u);
        tb_lanes x48 = tb_lanes_bits(0u);
        tb_lanes x134 = tb_lanes_bits(0u);
        tb_lanes x135 = tb_lanes_bits(0u);
        tb_lanes x136 = tb_lanes_bits(0u);
        tb_lanes x266 = tb_lanes_bits(0u);
        tb_lanes x267 = tb_lanes_bits(0u);
        tb_lanes x268 = tb_lanes_bits(0u);
        tb_lanes x273 = tb_lanes_bits(0u);
        tb_lanes x274 = tb_lanes_bits(0u);
        tb_lanes x275 = tb_lanes_bits(0u);
        tb_lanes x276 = tb_lanes_bits(0u);
        tb_lanes x685 = tb_lanes_bits(0u);
        tb_lanes x686 = tb_lanes_bits(0u);
        tb_lanes x687 = tb_lanes_bits(0u);
        tb_lanes x688 = tb_lanes_bits(0u);
        tb_lanes x689 = tb_lanes_bits(0u);
        tb_lanes x742 = tb_lanes_bits(0u);
        tb_lanes x743 = tb_lanes_bits(0u);
        tb_lanes x744 = tb_lanes_bits(0u);
        tb_lanes x745 = tb_lanes_bits(0u);
        tb_lanes x746 = tb_lanes_bits(0u);
        const tb_lanes4 v107 = tb_soft_sample(&context->slots[0], &context->slots[1], in[10], in[11], v106);
        const tb_lanes v116 = tb_lanes_mul_f(v107.part[0], v112);
        const tb_lanes v117 = tb_lanes_mul_f(v107.part[1], v113);
        const tb_lanes v118 = tb_lanes_mul_f(v107.part[2], v114);
        const tb_lanes v119 = tb_lanes_mul_f(v107.part[3], v115);
        const tb_lanes v124 = tb_lanes_lt_f(v119, v123);
        const tb_lanes v125 = tb_lanes_not(v124);
        x47 = v124;
        if (tb_lanes_any(v125))
        {
            const tb_lanes v132 = x48;
            const tb_lanes v133 = tb_lanes_select(v125, v131, v132);
            x48 = v133;
            if (tb_lanes_any(v131))
            {
                const tb_lanes v139 = x134;
                const tb_lanes v140 = tb_lanes_select(v125, in[20], v139);
                x134 = v140;
                const tb_lanes v147 = x135;
                const tb_lanes v148 = tb_lanes_select(v125, v146, v147);
                x135 = v148;
                const tb_lanes v150 = tb_lanes_and(v140, tb_lanes_bits(0x1u));
                const tb_lanes v152 = tb_lanes_and(v148, tb_lanes_bits(0x1u));
                const tb_lanes v153 = tb_lanes_eq_i(v150, v152);
                const tb_lanes v154 = x136;
                const tb_lanes v155 = tb_lanes_select(v125, v153, v154);
                x136 = v155;
                const tb_lanes v156 = tb_lanes_select(v125, v155, v133);
                x48 = v156;
            }
            const tb_lanes v158 = x48;
            const tb_lanes v159 = tb_lanes_select(v125, v158, v124);
            x47 = v159;
        }
        const tb_lanes v161 = x47;
        x0 = tb_lanes_or(x0, v161);
        const tb_lanes4 v349 = tb_soft_sample(&context->slots[2], &context->slots[1], in[10], in[11], v348);
        const tb_lanes v354 = tb_lanes_mul_f(v349.part[0], tb_lanes_bits(0x40000000u));
        const tb_lanes v355 = tb_lanes_mul_f(v349.part[1], tb_lanes_bits(0x40000000u));
        const tb_lanes v356 = tb_lanes_mul_f(v349.part[2], tb_lanes_bits(0x40000000u));
        const tb_lanes v357 = tb_lanes_sub_f(v354, tb_lanes_bits(0x3f800000u));
        const tb_lanes v358 = tb_lanes_sub_f(v355, tb_lanes_bits(0x3f800000u));
        const tb_lanes v359 = tb_lanes_sub_f(v356, tb_lanes_bits(0x3f800000u));
        x266 = v357;
        x267 = v358;
        x268 = v359;
        const tb_lanes v364 = tb_lanes_mul_f(v357, v362);
        const tb_lanes v365 = tb_lanes_mul_f(v358, v362);
        x266 = v364;
        x267 = v365;
        if (tb_lanes_any(v371))
        {
            const tb_lanes4 v381 = tb_soft_sample(&context->slots[6], &context->slots[1], in[18], in[19], v380);
            const tb_lanes v386 = tb_lanes_mul_f(v381.part[0], tb_lanes_bits(0x40000000u));
            const tb_lanes v387 = tb_lanes_mul_f(v381.part[1], tb_lanes_bits(0x40000000u));
            const tb_lanes v388 = tb_lanes_mul_f(v381.part[2], tb_lanes_bits(0x40000000u));
            const tb_lanes v389 = tb_lanes_sub_f(v386, tb_lanes_bits(0x3f800000u));
            const tb_lanes v390 = tb_lanes_sub_f(v387, tb_lanes_bits(0x3f800000u));
            const tb_lanes v391 = tb_lanes_sub_f(v388, tb_lanes_bits(0x3f800000u));
            const tb_lanes v396 = tb_lanes_mul_f(v389, v395);
            const tb_lanes v397 = tb_lanes_mul_f(v390, v395);
            const tb_lanes v398 = tb_lanes_add_f(v364, v396);
            const tb_lanes v399 = tb_lanes_add_f(v365, v397);
            const tb_lanes v400 = tb_lanes_mul_f(v359, v391);
            x266 = v398;
            x267 = v399;
            x268 = v400;
        }
        const tb_lanes v402 = tb_lanes_mul_f(in[7], in[7]);
        const tb_lanes v403 = tb_lanes_mul_f(in[8], in[8]);
        const tb_lanes v404 = tb_lanes_add_f(v402, v403);
        const tb_lanes v405 = tb_lanes_mul_f(in[9], in[9]);
        const tb_lanes v406 = tb_lanes_add_f(v404, v405);
        const tb_lanes v407 = tb_lanes_rsqrt_f(v406);
        const tb_lanes v408 = tb_lanes_mul_f(in[7], v407);
        const tb_lanes v409 = tb_lanes_mul_f(in[8], v407);
        const tb_lanes v410 = tb_lanes_mul_f(in[9], v407);
        x273 = v408;
        x274 = v409;
        x275 = v410;
        x276 = v416;
        if (tb_lanes_any(v416))
        {
            const tb_lanes v429 = tb_lanes_and(in[20], tb_lanes_bits(0x1u));
            const tb_lanes v432 = tb_lanes_eq_i(v429, v431);
            x276 = v432;
        }
        const tb_lanes v434 = x276;
        const tb_lanes v435 = tb_lanes_neg_f(v408);
        const tb_lanes v436 = tb_lanes_neg_f(v409);
        const tb_lanes v437 = tb_lanes_neg_f(v410);
        const tb_lanes v438 = tb_lanes_select(v434, v435, v408);
        x273 = v438;
        const tb_lanes v439 = tb_lanes_select(v434, v436, v409);
        x274 = v439;
        const tb_lanes v440 = tb_lanes_select(v434, v437, v410);
        x275 = v440;
        const tb_lanes4 v446 = tb_soft_sample(&context->slots[3], &context->slots[1], in[10], in[11], v445);
        const tb_lanes v453 = tb_lanes_max_f(v116, tb_lanes_bits(0x0u));
        const tb_lanes v454 = tb_lanes_min_f(v453, tb_lanes_bits(0x3f800000u));
        const tb_lanes v457 = tb_lanes_max_f(v117, tb_lanes_bits(0x0u));
        const tb_lanes v458 = tb_lanes_min_f(v457, tb_lanes_bits(0x3f800000u));
        const tb_lanes v461 = tb_lanes_max_f(v118, tb_lanes_bits(0x0u));
        const tb_lanes v462 = tb_lanes_min_f(v461, tb_lanes_bits(0x3f800000u));
        const tb_lanes v467 = x273;
        const tb_lanes v468 = x274;
        const tb_lanes v469 = x275;
        const tb_lanes v470 = x266;
        const tb_lanes v471 = x267;
        const tb_lanes v472 = x268;
        const tb_lanes v519 = tb_lanes_ddx_f(in[4]);
        const tb_lanes v520 = tb_lanes_ddx_f(in[5]);
        const tb_lanes v521 = tb_lanes_ddx_f(in[6]);
        const tb_lanes v522 = tb_lanes_ddy_f(in[4]);
        const tb_lanes v523 = tb_lanes_ddy_f(in[5]);
        const tb_lanes v524 = tb_lanes_ddy_f(in[6]);
        const tb_lanes v525 = tb_lanes_ddx_f(in[10]);
        const tb_lanes v526 = tb_lanes_ddx_f(in[11]);
        const tb_lanes v527 = tb_lanes_ddy_f(in[10]);
        const tb_lanes v528 = tb_lanes_ddy_f(in[11]);
        const tb_lanes v529 = tb_lanes_mul_f(v524, v468);
        const tb_lanes v530 = tb_lanes_mul_f(v523, v469);
        const tb_lanes v531 = tb_lanes_sub_f(v530, v529);
        const tb_lanes v532 = tb_lanes_mul_f(v522, v469);
        const tb_lanes v533 = tb_lanes_mul_f(v524, v467);
        const tb_lanes v534 = tb_lanes_sub_f(v533, v532);
        const tb_lanes v535 = tb_lanes_mul_f(v523, v467);
        const tb_lanes v536 = tb_lanes_mul_f(v522, v468);
        const tb_lanes v537 = tb_lanes_sub_f(v536, v535);
        const tb_lanes v538 = tb_lanes_mul_f(v469, v520);
        const tb_lanes v539 = tb_lanes_mul_f(v468, v521);
        const tb_lanes v540 = tb_lanes_sub_f(v539, v538);
        const tb_lanes v541 = tb_lanes_mul_f(v467, v521);
        const tb_lanes v542 = tb_lanes_mul_f(v469, v519);
        const tb_lanes v543 = tb_lanes_sub_f(v542, v541);
        const tb_lanes v544 = tb_lanes_mul_f(v468, v519);
        const tb_lanes v545 = tb_lanes_mul_f(v467, v520);
        const tb_lanes v546 = tb_lanes_sub_f(v545, v544);
        const tb_lanes v547 = tb_lanes_mul_f(v531, v525);
        const tb_lanes v548 = tb_lanes_mul_f(v534, v525);
        const tb_lanes v549 = tb_lanes_mul_f(v537, v525);
        const tb_lanes v550 = tb_lanes_mul_f(v540, v527);
        const tb_lanes v551 = tb_lanes_mul_f(v543, v527);
        const tb_lanes v552 = tb_lanes_mul_f(v546, v527);
        const tb_lanes v553 = tb_lanes_add_f(v547, v550);
        const tb_lanes v554 = tb_lanes_add_f(v548, v551);
        const tb_lanes v555 = tb_lanes_add_f(v549, v552);
        const tb_lanes v556 = tb_lanes_mul_f(v531, v526);
        const tb_lanes v557 = tb_lanes_mul_f(v534, v526);
        const tb_lanes v558 = tb_lanes_mul_f(v537, v526);
        const tb_lanes v559 = tb_lanes_mul_f(v540, v528);
        const tb_lanes v560 = tb_lanes_mul_f(v543, v528);
        const tb_lanes v561 = tb_lanes_mul_f(v546, v528);
        const tb_lanes v562 = tb_lanes_add_f(v556, v559);
        const tb_lanes v563 = tb_lanes_add_f(v557, v560);
        const tb_lanes v564 = tb_lanes_add_f(v558, v561);
        const tb_lanes v565 = tb_lanes_mul_f(v553, v553);
        const tb_lanes v566 = tb_lanes_mul_f(v554, v554);
        const tb_lanes v567 = tb_lanes_add_f(v565, v566);
        const tb_lanes v568 = tb_lanes_mul_f(v555, v555);
        const tb_lanes v569 = tb_lanes_add_f(v567, v568);
        const tb_lanes v570 = tb_lanes_mul_f(v562, v562);
        const tb_lanes v571 = tb_lanes_mul_f(v563, v563);
        const tb_lanes v572 = tb_lanes_add_f(v570, v571);
        const tb_lanes v573 = tb_lanes_mul_f(v564, v564);
        const tb_lanes v574 = tb_lanes_add_f(v572, v573);
        const tb_lanes v575 = tb_lanes_max_f(v569, v574);
        const tb_lanes v576 = tb_lanes_mul_f(v521, v523);
        const tb_lanes v577 = tb_lanes_mul_f(v520, v524);
        const tb_lanes v578 = tb_lanes_sub_f(v577, v576);
        const tb_lanes v579 = tb_lanes_mul_f(v519, v524);
        const tb_lanes v580 = tb_lanes_mul_f(v521, v522);
        const tb_lanes v581 = tb_lanes_sub_f(v580, v579);
        const tb_lanes v582 = tb_lanes_mul_f(v520, v522);
        const tb_lanes v583 = tb_lanes_mul_f(v519, v523);
        const tb_lanes v584 = tb_lanes_sub_f(v583, v582);
        const tb_lanes v585 = tb_lanes_mul_f(v578, v467);
        const tb_lanes v586 = tb_lanes_mul_f(v581, v468);
        const tb_lanes v587 = tb_lanes_add_f(v585, v586);
        const tb_lanes v588 = tb_lanes_mul_f(v584, v469);
        const tb_lanes v589 = tb_lanes_add_f(v587, v588);
        const tb_lanes v590 = tb_lanes_lt_f(v589, tb_lanes_bits(0x0u));
        const tb_lanes v591 = tb_lanes_select(v590, tb_lanes_bits(0xbf800000u), tb_lanes_bits(0x3f800000u));
        const tb_lanes v592 = tb_lanes_max_f(v575, tb_lanes_bits(0x1e3ce508u));
        const tb_lanes v593 = tb_lanes_rsqrt_f(v592);
        const tb_lanes v594 = tb_lanes_mul_f(v593, v591);
        const tb_lanes v595 = tb_lanes_mul_f(v470, v594);
        const tb_lanes v596 = tb_lanes_mul_f(v553, v595);
        const tb_lanes v597 = tb_lanes_mul_f(v554, v595);
        const tb_lanes v598 = tb_lanes_mul_f(v555, v595);
        const tb_lanes v599 = tb_lanes_mul_f(v471, v594);
        const tb_lanes v600 = tb_lanes_mul_f(v562, v599);
        const tb_lanes v601 = tb_lanes_mul_f(v563, v599);
        const tb_lanes v602 = tb_lanes_mul_f(v564, v599);
        const tb_lanes v603 = tb_lanes_sub_f(v596, v600);
        const tb_lanes v604 = tb_lanes_sub_f(v597, v601);
        const tb_lanes v605 = tb_lanes_sub_f(v598, v602);
        const tb_lanes v606 = tb_lanes_mul_f(v467, v472);
        const tb_lanes v607 = tb_lanes_mul_f(v468, v472);
        const tb_lanes v608 = tb_lanes_mul_f(v469, v472);
        const tb_lanes v609 = tb_lanes_add_f(v603, v606);
        const tb_lanes v610 = tb_lanes_add_f(v604, v607);
        const tb_lanes v611 = tb_lanes_add_f(v605, v608);
        const tb_lanes v612 = tb_lanes_mul_f(v609, v609);
        const tb_lanes v613 = tb_lanes_mul_f(v610, v610);
        const tb_lanes v614 = tb_lanes_add_f(v612, v613);
        const tb_lanes v615 = tb_lanes_mul_f(v611, v611);
        const tb_lanes v616 = tb_lanes_add_f(v614, v615);
        const tb_lanes v617 = tb_lanes_rsqrt_f(v616);
        const tb_lanes v618 = tb_lanes_mul_f(v609, v617);
        const tb_lanes v619 = tb_lanes_mul_f(v610, v617);
        const tb_lanes v620 = tb_lanes_mul_f(v611, v617);
        const tb_lanes v625 = tb_lanes_mul_f(v446.part[2], v622);
        const tb_lanes v628 = tb_lanes_max_f(v625, tb_lanes_bits(0x0u));
        const tb_lanes v629 = tb_lanes_min_f(v628, tb_lanes_bits(0x3f800000u));
        const tb_lanes v634 = tb_lanes_mul_f(v446.part[1], v630);
        const tb_lanes v637 = tb_lanes_max_f(v634, tb_lanes_bits(0x0u));
        const tb_lanes v638 = tb_lanes_min_f(v637, tb_lanes_bits(0x3f800000u));
        const tb_lanes4 v647 = tb_soft_sample(&context->slots[4], &context->slots[1], in[10], in[11], v646);
        const tb_lanes v652 = tb_lanes_sub_f(v647.part[0], tb_lanes_bits(0x3f800000u));
        const tb_lanes v653 = tb_lanes_mul_f(v639, v652);
        const tb_lanes v654 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v653);
        const tb_lanes v657 = tb_lanes_max_f(v654, tb_lanes_bits(0x0u));
        const tb_lanes v658 = tb_lanes_min_f(v657, tb_lanes_bits(0x3f800000u));
        const tb_lanes4 v663 = tb_soft_sample(&context->slots[5], &context->slots[1], in[10], in[11], v662);
        const tb_lanes v672 = tb_lanes_mul_f(v663.part[0], v668);
        const tb_lanes v673 = tb_lanes_mul_f(v663.part[1], v669);
        const tb_lanes v674 = tb_lanes_mul_f(v663.part[2], v670);
        x689 = tb_lanes_bits(0u);
        const tb_lanes v698 = tb_lanes_abs_f(v618);
        const tb_lanes v699 = tb_lanes_abs_f(v619);
        const tb_lanes v700 = tb_lanes_add_f(v698, v699);
        const tb_lanes v701 = tb_lanes_abs_f(v620);
        const tb_lanes v702 = tb_lanes_add_f(v700, v701);
        const tb_lanes v703 = tb_lanes_div_f(v618, v702);
        const tb_lanes v704 = tb_lanes_div_f(v619, v702);
        const tb_lanes v705 = tb_lanes_le_f(tb_lanes_bits(0x0u), v620);
        const tb_lanes v706 = x687;
        const tb_lanes v707 = tb_lanes_select(v705, v703, v706);
        x687 = v707;
        const tb_lanes v708 = x688;
        const tb_lanes v709 = tb_lanes_select(v705, v704, v708);
        x688 = v709;
        x689 = tb_lanes_or(x689, v705);
        const tb_lanes v711 = tb_lanes_not(x689);
        if (tb_lanes_any(v711))
        {
            const tb_lanes v712 = tb_lanes_le_f(tb_lanes_bits(0x0u), v703);
            const tb_lanes v713 = tb_lanes_select(v712, tb_lanes_bits(0x3f800000u), tb_lanes_bits(0xbf800000u));
            const tb_lanes v714 = tb_lanes_le_f(tb_lanes_bits(0x0u), v704);
            const tb_lanes v715 = tb_lanes_select(v714, tb_lanes_bits(0x3f800000u), tb_lanes_bits(0xbf800000u));
            const tb_lanes v716 = x685;
            const tb_lanes v717 = tb_lanes_select(v711, v713, v716);
            x685 = v717;
            const tb_lanes v718 = x686;
            const tb_lanes v719 = tb_lanes_select(v711, v715, v718);
            x686 = v719;
            const tb_lanes v720 = tb_lanes_abs_f(v704);
            const tb_lanes v721 = tb_lanes_abs_f(v703);
            const tb_lanes v722 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v720);
            const tb_lanes v723 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v721);
            const tb_lanes v724 = tb_lanes_mul_f(v722, v717);
            const tb_lanes v725 = tb_lanes_mul_f(v723, v719);
            const tb_lanes v726 = x687;
            const tb_lanes v727 = tb_lanes_select(v711, v724, v726);
            x687 = v727;
            const tb_lanes v728 = x688;
            const tb_lanes v729 = tb_lanes_select(v711, v725, v728);
            x688 = v729;
            x689 = tb_lanes_or(x689, v711);
        }
        const tb_lanes v730 = x687;
        const tb_lanes v731 = x688;
        x746 = tb_lanes_bits(0u);
        const tb_lanes v754 = tb_lanes_le_f(in[17], tb_lanes_bits(0x0u));
        const tb_lanes v755 = x744;
        const tb_lanes v756 = tb_lanes_select(v754, tb_lanes_bits(0x40000000u), v755);
        x744 = v756;
        const tb_lanes v757 = x745;
        const tb_lanes v758 = tb_lanes_select(v754, tb_lanes_bits(0x40000000u), v757);
        x745 = v758;
        x746 = tb_lanes_or(x746, v754);
        const tb_lanes v760 = tb_lanes_not(x746);
        if (tb_lanes_any(v760))
        {
            const tb_lanes v761 = tb_lanes_div_f(in[15], in[17]);
            const tb_lanes v762 = tb_lanes_div_f(in[16], in[17]);
            const tb_lanes v763 = tb_lanes_div_f(in[12], in[14]);
            const tb_lanes v764 = tb_lanes_div_f(in[13], in[14]);
            const tb_lanes v765 = tb_lanes_sub_f(v761, v763);
            const tb_lanes v766 = tb_lanes_sub_f(v762, v764);
            const tb_lanes v767 = x742;
            const tb_lanes v768 = tb_lanes_select(v760, v765, v767);
            x742 = v768;
            const tb_lanes v769 = x743;
            const tb_lanes v770 = tb_lanes_select(v760, v766, v769);
            x743 = v770;
            const tb_lanes v771 = tb_lanes_mul_f(v768, tb_lanes_bits(0x3f000000u));
            const tb_lanes v772 = tb_lanes_mul_f(v770, tb_lanes_bits(0xbf000000u));
            const tb_lanes v773 = tb_lanes_max_f(v771, tb_lanes_bits(0xc0000000u));
            const tb_lanes v774 = tb_lanes_min_f(v773, tb_lanes_bits(0x40000000u));
            const tb_lanes v775 = tb_lanes_max_f(v772, tb_lanes_bits(0xc0000000u));
            const tb_lanes v776 = tb_lanes_min_f(v775, tb_lanes_bits(0x40000000u));
            const tb_lanes v777 = x744;
            const tb_lanes v778 = tb_lanes_select(v760, v774, v777);
            x744 = v778;
            const tb_lanes v779 = x745;
            const tb_lanes v780 = tb_lanes_select(v760, v776, v779);
            x745 = v780;
            x746 = tb_lanes_or(x746, v760);
        }
        const tb_lanes v781 = x744;
        const tb_lanes v782 = x745;
        out[0] = v454;
        out[1] = v458;
        out[2] = v462;
        out[3] = tb_lanes_bits(0x3f800000u);
        out[4] = v730;
        out[5] = v731;
        out[6] = v629;
        out[7] = v638;
        out[8] = v658;
        out[9] = v735;
        out[10] = v672;
        out[11] = v673;
        out[12] = v674;
        out[13] = tb_lanes_bits(0x3f800000u);
        out[14] = v781;
        out[15] = v782;
        out[16] = x0;
        in += 21;
        out += 17;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 8, tb_soft_outputs, 5,
    tb_soft_slots, 7, 21, 16, true, true};
/* coverage-on */
