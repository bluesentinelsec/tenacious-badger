/* clang-format off */
/* MainMaskedPS of /Engine/Private/Material.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Material_MainMaskedPS
#define TB_SOFT_HASH UINT64_C(0x91b44768c91bc41f)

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
    const tb_lanes v347 = tb_soft_constant(context, 1, 220);
    const tb_lanes v379 = tb_soft_constant(context, 1, 152);
    const tb_lanes v385 = tb_soft_constant(context, 1, 232);
    const tb_lanes v387 = tb_lanes_and(v385, tb_lanes_bits(0x4u));
    const tb_lanes v388 = tb_lanes_ne_i(v387, tb_lanes_bits(0x0u));
    const tb_lanes v397 = tb_soft_constant(context, 1, 220);
    const tb_lanes v430 = tb_soft_constant(context, 1, 268);
    const tb_lanes v448 = tb_soft_constant(context, 1, 232);
    const tb_lanes v450 = tb_lanes_and(v448, tb_lanes_bits(0x1u));
    const tb_lanes v451 = tb_lanes_ne_i(v450, tb_lanes_bits(0x0u));
    const tb_lanes v459 = tb_soft_constant(context, 1, 232);
    const tb_lanes v461 = tb_lanes_and(v459, tb_lanes_bits(0x2u));
    const tb_lanes v462 = tb_lanes_ne_i(v461, tb_lanes_bits(0x0u));
    const tb_lanes v466 = tb_lanes_and(v462, tb_lanes_bits(0x1u));
    const tb_lanes v480 = tb_soft_constant(context, 1, 220);
    const tb_lanes v661 = tb_soft_constant(context, 1, 148);
    const tb_lanes v670 = tb_soft_constant(context, 1, 144);
    const tb_lanes v680 = tb_soft_constant(context, 1, 208);
    const tb_lanes v687 = tb_soft_constant(context, 1, 220);
    const tb_lanes v704 = tb_soft_constant(context, 1, 220);
    const tb_lanes v710 = tb_soft_constant(context, 1, 192);
    const tb_lanes v711 = tb_soft_constant(context, 1, 196);
    const tb_lanes v712 = tb_soft_constant(context, 1, 200);
    const tb_lanes v724 = tb_soft_constant(context, 1, 232);
    const tb_lanes v726 = tb_lanes_and(v724, tb_lanes_bits(0x10u));
    const tb_lanes v727 = tb_lanes_ne_i(v726, tb_lanes_bits(0x0u));
    const tb_lanes v728 = tb_lanes_select(v727, tb_lanes_bits(0x0u), tb_lanes_bits(0x3f800000u));
    const tb_lanes v784 = tb_soft_constant(context, 1, 156);
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x0 = tb_lanes_bits(0u);
        tb_lanes x47 = tb_lanes_bits(0u);
        tb_lanes x48 = tb_lanes_bits(0u);
        tb_lanes x134 = tb_lanes_bits(0u);
        tb_lanes x135 = tb_lanes_bits(0u);
        tb_lanes x136 = tb_lanes_bits(0u);
        tb_lanes x269 = tb_lanes_bits(0u);
        tb_lanes x270 = tb_lanes_bits(0u);
        tb_lanes x271 = tb_lanes_bits(0u);
        tb_lanes x276 = tb_lanes_bits(0u);
        tb_lanes x277 = tb_lanes_bits(0u);
        tb_lanes x278 = tb_lanes_bits(0u);
        tb_lanes x279 = tb_lanes_bits(0u);
        tb_lanes x734 = tb_lanes_bits(0u);
        tb_lanes x735 = tb_lanes_bits(0u);
        tb_lanes x736 = tb_lanes_bits(0u);
        tb_lanes x737 = tb_lanes_bits(0u);
        tb_lanes x738 = tb_lanes_bits(0u);
        tb_lanes x791 = tb_lanes_bits(0u);
        tb_lanes x792 = tb_lanes_bits(0u);
        tb_lanes x793 = tb_lanes_bits(0u);
        tb_lanes x794 = tb_lanes_bits(0u);
        tb_lanes x795 = tb_lanes_bits(0u);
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
        const tb_lanes4 v348 = tb_soft_sample(&context->slots[2], &context->slots[1], in[10], in[11], v347);
        const tb_lanes v363 = tb_lanes_mul_f(v348.part[0], tb_lanes_bits(0x40000000u));
        const tb_lanes v364 = tb_lanes_mul_f(v348.part[1], tb_lanes_bits(0x40000000u));
        const tb_lanes v365 = tb_lanes_sub_f(v363, tb_lanes_bits(0x3f800000u));
        const tb_lanes v366 = tb_lanes_sub_f(v364, tb_lanes_bits(0x3f800000u));
        const tb_lanes v367 = tb_lanes_mul_f(v365, v365);
        const tb_lanes v368 = tb_lanes_mul_f(v366, v366);
        const tb_lanes v369 = tb_lanes_add_f(v367, v368);
        const tb_lanes v370 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v369);
        const tb_lanes v374 = tb_lanes_max_f(v370, tb_lanes_bits(0x0u));
        const tb_lanes v375 = tb_lanes_min_f(v374, tb_lanes_bits(0x3f800000u));
        const tb_lanes v376 = tb_lanes_sqrt_f(v375);
        x269 = v365;
        x270 = v366;
        x271 = v376;
        const tb_lanes v381 = tb_lanes_mul_f(v365, v379);
        const tb_lanes v382 = tb_lanes_mul_f(v366, v379);
        x269 = v381;
        x270 = v382;
        if (tb_lanes_any(v388))
        {
            const tb_lanes4 v398 = tb_soft_sample(&context->slots[6], &context->slots[1], in[18], in[19], v397);
            const tb_lanes v413 = tb_lanes_mul_f(v398.part[0], tb_lanes_bits(0x40000000u));
            const tb_lanes v414 = tb_lanes_mul_f(v398.part[1], tb_lanes_bits(0x40000000u));
            const tb_lanes v415 = tb_lanes_sub_f(v413, tb_lanes_bits(0x3f800000u));
            const tb_lanes v416 = tb_lanes_sub_f(v414, tb_lanes_bits(0x3f800000u));
            const tb_lanes v417 = tb_lanes_mul_f(v415, v415);
            const tb_lanes v418 = tb_lanes_mul_f(v416, v416);
            const tb_lanes v419 = tb_lanes_add_f(v417, v418);
            const tb_lanes v420 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v419);
            const tb_lanes v424 = tb_lanes_max_f(v420, tb_lanes_bits(0x0u));
            const tb_lanes v425 = tb_lanes_min_f(v424, tb_lanes_bits(0x3f800000u));
            const tb_lanes v426 = tb_lanes_sqrt_f(v425);
            const tb_lanes v431 = tb_lanes_mul_f(v415, v430);
            const tb_lanes v432 = tb_lanes_mul_f(v416, v430);
            const tb_lanes v433 = tb_lanes_add_f(v381, v431);
            const tb_lanes v434 = tb_lanes_add_f(v382, v432);
            const tb_lanes v435 = tb_lanes_mul_f(v376, v426);
            x269 = v433;
            x270 = v434;
            x271 = v435;
        }
        const tb_lanes v437 = tb_lanes_mul_f(in[7], in[7]);
        const tb_lanes v438 = tb_lanes_mul_f(in[8], in[8]);
        const tb_lanes v439 = tb_lanes_add_f(v437, v438);
        const tb_lanes v440 = tb_lanes_mul_f(in[9], in[9]);
        const tb_lanes v441 = tb_lanes_add_f(v439, v440);
        const tb_lanes v442 = tb_lanes_rsqrt_f(v441);
        const tb_lanes v443 = tb_lanes_mul_f(in[7], v442);
        const tb_lanes v444 = tb_lanes_mul_f(in[8], v442);
        const tb_lanes v445 = tb_lanes_mul_f(in[9], v442);
        x276 = v443;
        x277 = v444;
        x278 = v445;
        x279 = v451;
        if (tb_lanes_any(v451))
        {
            const tb_lanes v464 = tb_lanes_and(in[20], tb_lanes_bits(0x1u));
            const tb_lanes v467 = tb_lanes_eq_i(v464, v466);
            x279 = v467;
        }
        const tb_lanes v469 = x279;
        const tb_lanes v470 = tb_lanes_neg_f(v443);
        const tb_lanes v471 = tb_lanes_neg_f(v444);
        const tb_lanes v472 = tb_lanes_neg_f(v445);
        const tb_lanes v473 = tb_lanes_select(v469, v470, v443);
        x276 = v473;
        const tb_lanes v474 = tb_lanes_select(v469, v471, v444);
        x277 = v474;
        const tb_lanes v475 = tb_lanes_select(v469, v472, v445);
        x278 = v475;
        const tb_lanes4 v481 = tb_soft_sample(&context->slots[3], &context->slots[1], in[10], in[11], v480);
        const tb_lanes v489 = tb_lanes_max_f(v116, tb_lanes_bits(0x0u));
        const tb_lanes v490 = tb_lanes_min_f(v489, tb_lanes_bits(0x3f800000u));
        const tb_lanes v494 = tb_lanes_max_f(v117, tb_lanes_bits(0x0u));
        const tb_lanes v495 = tb_lanes_min_f(v494, tb_lanes_bits(0x3f800000u));
        const tb_lanes v499 = tb_lanes_max_f(v118, tb_lanes_bits(0x0u));
        const tb_lanes v500 = tb_lanes_min_f(v499, tb_lanes_bits(0x3f800000u));
        const tb_lanes v506 = x276;
        const tb_lanes v507 = x277;
        const tb_lanes v508 = x278;
        const tb_lanes v509 = x269;
        const tb_lanes v510 = x270;
        const tb_lanes v511 = x271;
        const tb_lanes v558 = tb_lanes_ddx_f(in[4]);
        const tb_lanes v559 = tb_lanes_ddx_f(in[5]);
        const tb_lanes v560 = tb_lanes_ddx_f(in[6]);
        const tb_lanes v561 = tb_lanes_ddy_f(in[4]);
        const tb_lanes v562 = tb_lanes_ddy_f(in[5]);
        const tb_lanes v563 = tb_lanes_ddy_f(in[6]);
        const tb_lanes v564 = tb_lanes_ddx_f(in[10]);
        const tb_lanes v565 = tb_lanes_ddx_f(in[11]);
        const tb_lanes v566 = tb_lanes_ddy_f(in[10]);
        const tb_lanes v567 = tb_lanes_ddy_f(in[11]);
        const tb_lanes v568 = tb_lanes_mul_f(v562, v508);
        const tb_lanes v569 = tb_lanes_mul_f(v563, v507);
        const tb_lanes v570 = tb_lanes_sub_f(v568, v569);
        const tb_lanes v571 = tb_lanes_mul_f(v563, v506);
        const tb_lanes v572 = tb_lanes_mul_f(v561, v508);
        const tb_lanes v573 = tb_lanes_sub_f(v571, v572);
        const tb_lanes v574 = tb_lanes_mul_f(v561, v507);
        const tb_lanes v575 = tb_lanes_mul_f(v562, v506);
        const tb_lanes v576 = tb_lanes_sub_f(v574, v575);
        const tb_lanes v577 = tb_lanes_mul_f(v507, v560);
        const tb_lanes v578 = tb_lanes_mul_f(v508, v559);
        const tb_lanes v579 = tb_lanes_sub_f(v577, v578);
        const tb_lanes v580 = tb_lanes_mul_f(v508, v558);
        const tb_lanes v581 = tb_lanes_mul_f(v506, v560);
        const tb_lanes v582 = tb_lanes_sub_f(v580, v581);
        const tb_lanes v583 = tb_lanes_mul_f(v506, v559);
        const tb_lanes v584 = tb_lanes_mul_f(v507, v558);
        const tb_lanes v585 = tb_lanes_sub_f(v583, v584);
        const tb_lanes v586 = tb_lanes_mul_f(v570, v564);
        const tb_lanes v587 = tb_lanes_mul_f(v573, v564);
        const tb_lanes v588 = tb_lanes_mul_f(v576, v564);
        const tb_lanes v589 = tb_lanes_mul_f(v579, v566);
        const tb_lanes v590 = tb_lanes_mul_f(v582, v566);
        const tb_lanes v591 = tb_lanes_mul_f(v585, v566);
        const tb_lanes v592 = tb_lanes_add_f(v586, v589);
        const tb_lanes v593 = tb_lanes_add_f(v587, v590);
        const tb_lanes v594 = tb_lanes_add_f(v588, v591);
        const tb_lanes v595 = tb_lanes_mul_f(v570, v565);
        const tb_lanes v596 = tb_lanes_mul_f(v573, v565);
        const tb_lanes v597 = tb_lanes_mul_f(v576, v565);
        const tb_lanes v598 = tb_lanes_mul_f(v579, v567);
        const tb_lanes v599 = tb_lanes_mul_f(v582, v567);
        const tb_lanes v600 = tb_lanes_mul_f(v585, v567);
        const tb_lanes v601 = tb_lanes_add_f(v595, v598);
        const tb_lanes v602 = tb_lanes_add_f(v596, v599);
        const tb_lanes v603 = tb_lanes_add_f(v597, v600);
        const tb_lanes v604 = tb_lanes_mul_f(v592, v592);
        const tb_lanes v605 = tb_lanes_mul_f(v593, v593);
        const tb_lanes v606 = tb_lanes_add_f(v604, v605);
        const tb_lanes v607 = tb_lanes_mul_f(v594, v594);
        const tb_lanes v608 = tb_lanes_add_f(v606, v607);
        const tb_lanes v609 = tb_lanes_mul_f(v601, v601);
        const tb_lanes v610 = tb_lanes_mul_f(v602, v602);
        const tb_lanes v611 = tb_lanes_add_f(v609, v610);
        const tb_lanes v612 = tb_lanes_mul_f(v603, v603);
        const tb_lanes v613 = tb_lanes_add_f(v611, v612);
        const tb_lanes v614 = tb_lanes_max_f(v608, v613);
        const tb_lanes v615 = tb_lanes_mul_f(v559, v563);
        const tb_lanes v616 = tb_lanes_mul_f(v560, v562);
        const tb_lanes v617 = tb_lanes_sub_f(v615, v616);
        const tb_lanes v618 = tb_lanes_mul_f(v560, v561);
        const tb_lanes v619 = tb_lanes_mul_f(v558, v563);
        const tb_lanes v620 = tb_lanes_sub_f(v618, v619);
        const tb_lanes v621 = tb_lanes_mul_f(v558, v562);
        const tb_lanes v622 = tb_lanes_mul_f(v559, v561);
        const tb_lanes v623 = tb_lanes_sub_f(v621, v622);
        const tb_lanes v624 = tb_lanes_mul_f(v617, v506);
        const tb_lanes v625 = tb_lanes_mul_f(v620, v507);
        const tb_lanes v626 = tb_lanes_add_f(v624, v625);
        const tb_lanes v627 = tb_lanes_mul_f(v623, v508);
        const tb_lanes v628 = tb_lanes_add_f(v626, v627);
        const tb_lanes v629 = tb_lanes_lt_f(v628, tb_lanes_bits(0x0u));
        const tb_lanes v630 = tb_lanes_select(v629, tb_lanes_bits(0xbf800000u), tb_lanes_bits(0x3f800000u));
        const tb_lanes v631 = tb_lanes_max_f(v614, tb_lanes_bits(0x1e3ce508u));
        const tb_lanes v632 = tb_lanes_rsqrt_f(v631);
        const tb_lanes v633 = tb_lanes_mul_f(v632, v630);
        const tb_lanes v634 = tb_lanes_mul_f(v509, v633);
        const tb_lanes v635 = tb_lanes_mul_f(v592, v634);
        const tb_lanes v636 = tb_lanes_mul_f(v593, v634);
        const tb_lanes v637 = tb_lanes_mul_f(v594, v634);
        const tb_lanes v638 = tb_lanes_mul_f(v510, v633);
        const tb_lanes v639 = tb_lanes_mul_f(v601, v638);
        const tb_lanes v640 = tb_lanes_mul_f(v602, v638);
        const tb_lanes v641 = tb_lanes_mul_f(v603, v638);
        const tb_lanes v642 = tb_lanes_sub_f(v635, v639);
        const tb_lanes v643 = tb_lanes_sub_f(v636, v640);
        const tb_lanes v644 = tb_lanes_sub_f(v637, v641);
        const tb_lanes v645 = tb_lanes_mul_f(v506, v511);
        const tb_lanes v646 = tb_lanes_mul_f(v507, v511);
        const tb_lanes v647 = tb_lanes_mul_f(v508, v511);
        const tb_lanes v648 = tb_lanes_add_f(v642, v645);
        const tb_lanes v649 = tb_lanes_add_f(v643, v646);
        const tb_lanes v650 = tb_lanes_add_f(v644, v647);
        const tb_lanes v651 = tb_lanes_mul_f(v648, v648);
        const tb_lanes v652 = tb_lanes_mul_f(v649, v649);
        const tb_lanes v653 = tb_lanes_add_f(v651, v652);
        const tb_lanes v654 = tb_lanes_mul_f(v650, v650);
        const tb_lanes v655 = tb_lanes_add_f(v653, v654);
        const tb_lanes v656 = tb_lanes_rsqrt_f(v655);
        const tb_lanes v657 = tb_lanes_mul_f(v648, v656);
        const tb_lanes v658 = tb_lanes_mul_f(v649, v656);
        const tb_lanes v659 = tb_lanes_mul_f(v650, v656);
        const tb_lanes v664 = tb_lanes_mul_f(v481.part[2], v661);
        const tb_lanes v668 = tb_lanes_max_f(v664, tb_lanes_bits(0x0u));
        const tb_lanes v669 = tb_lanes_min_f(v668, tb_lanes_bits(0x3f800000u));
        const tb_lanes v674 = tb_lanes_mul_f(v481.part[1], v670);
        const tb_lanes v678 = tb_lanes_max_f(v674, tb_lanes_bits(0x0u));
        const tb_lanes v679 = tb_lanes_min_f(v678, tb_lanes_bits(0x3f800000u));
        const tb_lanes4 v688 = tb_soft_sample(&context->slots[4], &context->slots[1], in[10], in[11], v687);
        const tb_lanes v693 = tb_lanes_sub_f(v688.part[0], tb_lanes_bits(0x3f800000u));
        const tb_lanes v694 = tb_lanes_mul_f(v680, v693);
        const tb_lanes v695 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v694);
        const tb_lanes v699 = tb_lanes_max_f(v695, tb_lanes_bits(0x0u));
        const tb_lanes v700 = tb_lanes_min_f(v699, tb_lanes_bits(0x3f800000u));
        const tb_lanes4 v705 = tb_soft_sample(&context->slots[5], &context->slots[1], in[10], in[11], v704);
        const tb_lanes v714 = tb_lanes_mul_f(v705.part[0], v710);
        const tb_lanes v715 = tb_lanes_mul_f(v705.part[1], v711);
        const tb_lanes v716 = tb_lanes_mul_f(v705.part[2], v712);
        x738 = tb_lanes_bits(0u);
        const tb_lanes v747 = tb_lanes_abs_f(v657);
        const tb_lanes v748 = tb_lanes_abs_f(v658);
        const tb_lanes v749 = tb_lanes_add_f(v747, v748);
        const tb_lanes v750 = tb_lanes_abs_f(v659);
        const tb_lanes v751 = tb_lanes_add_f(v749, v750);
        const tb_lanes v752 = tb_lanes_div_f(v657, v751);
        const tb_lanes v753 = tb_lanes_div_f(v658, v751);
        const tb_lanes v754 = tb_lanes_le_f(tb_lanes_bits(0x0u), v659);
        const tb_lanes v755 = x736;
        const tb_lanes v756 = tb_lanes_select(v754, v752, v755);
        x736 = v756;
        const tb_lanes v757 = x737;
        const tb_lanes v758 = tb_lanes_select(v754, v753, v757);
        x737 = v758;
        x738 = tb_lanes_or(x738, v754);
        const tb_lanes v760 = tb_lanes_not(x738);
        if (tb_lanes_any(v760))
        {
            const tb_lanes v761 = tb_lanes_le_f(tb_lanes_bits(0x0u), v752);
            const tb_lanes v762 = tb_lanes_select(v761, tb_lanes_bits(0x3f800000u), tb_lanes_bits(0xbf800000u));
            const tb_lanes v763 = tb_lanes_le_f(tb_lanes_bits(0x0u), v753);
            const tb_lanes v764 = tb_lanes_select(v763, tb_lanes_bits(0x3f800000u), tb_lanes_bits(0xbf800000u));
            const tb_lanes v765 = x734;
            const tb_lanes v766 = tb_lanes_select(v760, v762, v765);
            x734 = v766;
            const tb_lanes v767 = x735;
            const tb_lanes v768 = tb_lanes_select(v760, v764, v767);
            x735 = v768;
            const tb_lanes v769 = tb_lanes_abs_f(v753);
            const tb_lanes v770 = tb_lanes_abs_f(v752);
            const tb_lanes v771 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v769);
            const tb_lanes v772 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v770);
            const tb_lanes v773 = tb_lanes_mul_f(v771, v766);
            const tb_lanes v774 = tb_lanes_mul_f(v772, v768);
            const tb_lanes v775 = x736;
            const tb_lanes v776 = tb_lanes_select(v760, v773, v775);
            x736 = v776;
            const tb_lanes v777 = x737;
            const tb_lanes v778 = tb_lanes_select(v760, v774, v777);
            x737 = v778;
            x738 = tb_lanes_or(x738, v760);
        }
        const tb_lanes v779 = x736;
        const tb_lanes v780 = x737;
        x795 = tb_lanes_bits(0u);
        const tb_lanes v803 = tb_lanes_le_f(in[17], tb_lanes_bits(0x0u));
        const tb_lanes v804 = x793;
        const tb_lanes v805 = tb_lanes_select(v803, tb_lanes_bits(0x40000000u), v804);
        x793 = v805;
        const tb_lanes v806 = x794;
        const tb_lanes v807 = tb_lanes_select(v803, tb_lanes_bits(0x40000000u), v806);
        x794 = v807;
        x795 = tb_lanes_or(x795, v803);
        const tb_lanes v809 = tb_lanes_not(x795);
        if (tb_lanes_any(v809))
        {
            const tb_lanes v810 = tb_lanes_div_f(in[15], in[17]);
            const tb_lanes v811 = tb_lanes_div_f(in[16], in[17]);
            const tb_lanes v812 = tb_lanes_div_f(in[12], in[14]);
            const tb_lanes v813 = tb_lanes_div_f(in[13], in[14]);
            const tb_lanes v814 = tb_lanes_sub_f(v810, v812);
            const tb_lanes v815 = tb_lanes_sub_f(v811, v813);
            const tb_lanes v816 = x791;
            const tb_lanes v817 = tb_lanes_select(v809, v814, v816);
            x791 = v817;
            const tb_lanes v818 = x792;
            const tb_lanes v819 = tb_lanes_select(v809, v815, v818);
            x792 = v819;
            const tb_lanes v820 = tb_lanes_mul_f(v817, tb_lanes_bits(0x3f000000u));
            const tb_lanes v821 = tb_lanes_mul_f(v819, tb_lanes_bits(0xbf000000u));
            const tb_lanes v823 = tb_lanes_max_f(v820, tb_lanes_bits(0xc0000000u));
            const tb_lanes v824 = tb_lanes_min_f(v823, tb_lanes_bits(0x40000000u));
            const tb_lanes v826 = tb_lanes_max_f(v821, tb_lanes_bits(0xc0000000u));
            const tb_lanes v827 = tb_lanes_min_f(v826, tb_lanes_bits(0x40000000u));
            const tb_lanes v828 = x793;
            const tb_lanes v829 = tb_lanes_select(v809, v824, v828);
            x793 = v829;
            const tb_lanes v830 = x794;
            const tb_lanes v831 = tb_lanes_select(v809, v827, v830);
            x794 = v831;
            x795 = tb_lanes_or(x795, v809);
        }
        const tb_lanes v832 = x793;
        const tb_lanes v833 = x794;
        out[0] = v490;
        out[1] = v495;
        out[2] = v500;
        out[3] = v728;
        out[4] = v779;
        out[5] = v780;
        out[6] = v669;
        out[7] = v679;
        out[8] = v700;
        out[9] = v784;
        out[10] = v714;
        out[11] = v715;
        out[12] = v716;
        out[13] = tb_lanes_bits(0x3f800000u);
        out[14] = v832;
        out[15] = v833;
        out[16] = x0;
        in += 21;
        out += 17;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 8, tb_soft_outputs, 5,
    tb_soft_slots, 7, 21, 16, true, true};
/* coverage-on */
