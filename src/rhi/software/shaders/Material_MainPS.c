/* clang-format off */
/* MainPS of /Engine/Private/Material.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Material_MainPS
#define TB_SOFT_HASH UINT64_C(0xaa167e7982addb0d)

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
    const tb_lanes v296 = tb_soft_constant(context, 1, 220);
    const tb_lanes v328 = tb_soft_constant(context, 1, 152);
    const tb_lanes v334 = tb_soft_constant(context, 1, 232);
    const tb_lanes v336 = tb_lanes_and(v334, tb_lanes_bits(0x4u));
    const tb_lanes v337 = tb_lanes_ne_i(v336, tb_lanes_bits(0x0u));
    const tb_lanes v346 = tb_soft_constant(context, 1, 220);
    const tb_lanes v379 = tb_soft_constant(context, 1, 268);
    const tb_lanes v397 = tb_soft_constant(context, 1, 232);
    const tb_lanes v399 = tb_lanes_and(v397, tb_lanes_bits(0x1u));
    const tb_lanes v400 = tb_lanes_ne_i(v399, tb_lanes_bits(0x0u));
    const tb_lanes v408 = tb_soft_constant(context, 1, 232);
    const tb_lanes v410 = tb_lanes_and(v408, tb_lanes_bits(0x2u));
    const tb_lanes v411 = tb_lanes_ne_i(v410, tb_lanes_bits(0x0u));
    const tb_lanes v415 = tb_lanes_and(v411, tb_lanes_bits(0x1u));
    const tb_lanes v429 = tb_soft_constant(context, 1, 220);
    const tb_lanes v610 = tb_soft_constant(context, 1, 148);
    const tb_lanes v619 = tb_soft_constant(context, 1, 144);
    const tb_lanes v629 = tb_soft_constant(context, 1, 208);
    const tb_lanes v636 = tb_soft_constant(context, 1, 220);
    const tb_lanes v653 = tb_soft_constant(context, 1, 220);
    const tb_lanes v659 = tb_soft_constant(context, 1, 192);
    const tb_lanes v660 = tb_soft_constant(context, 1, 196);
    const tb_lanes v661 = tb_soft_constant(context, 1, 200);
    const tb_lanes v673 = tb_soft_constant(context, 1, 232);
    const tb_lanes v675 = tb_lanes_and(v673, tb_lanes_bits(0x10u));
    const tb_lanes v676 = tb_lanes_ne_i(v675, tb_lanes_bits(0x0u));
    const tb_lanes v677 = tb_lanes_select(v676, tb_lanes_bits(0x0u), tb_lanes_bits(0x3f800000u));
    const tb_lanes v733 = tb_soft_constant(context, 1, 156);
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x218 = tb_lanes_bits(0u);
        tb_lanes x219 = tb_lanes_bits(0u);
        tb_lanes x220 = tb_lanes_bits(0u);
        tb_lanes x225 = tb_lanes_bits(0u);
        tb_lanes x226 = tb_lanes_bits(0u);
        tb_lanes x227 = tb_lanes_bits(0u);
        tb_lanes x228 = tb_lanes_bits(0u);
        tb_lanes x683 = tb_lanes_bits(0u);
        tb_lanes x684 = tb_lanes_bits(0u);
        tb_lanes x685 = tb_lanes_bits(0u);
        tb_lanes x686 = tb_lanes_bits(0u);
        tb_lanes x687 = tb_lanes_bits(0u);
        tb_lanes x740 = tb_lanes_bits(0u);
        tb_lanes x741 = tb_lanes_bits(0u);
        tb_lanes x742 = tb_lanes_bits(0u);
        tb_lanes x743 = tb_lanes_bits(0u);
        tb_lanes x744 = tb_lanes_bits(0u);
        const tb_lanes4 v99 = tb_soft_sample(&context->slots[0], &context->slots[1], in[10], in[11], v98);
        const tb_lanes v108 = tb_lanes_mul_f(v99.part[0], v104);
        const tb_lanes v109 = tb_lanes_mul_f(v99.part[1], v105);
        const tb_lanes v110 = tb_lanes_mul_f(v99.part[2], v106);
        const tb_lanes4 v297 = tb_soft_sample(&context->slots[2], &context->slots[1], in[10], in[11], v296);
        const tb_lanes v312 = tb_lanes_mul_f(v297.part[0], tb_lanes_bits(0x40000000u));
        const tb_lanes v313 = tb_lanes_mul_f(v297.part[1], tb_lanes_bits(0x40000000u));
        const tb_lanes v314 = tb_lanes_sub_f(v312, tb_lanes_bits(0x3f800000u));
        const tb_lanes v315 = tb_lanes_sub_f(v313, tb_lanes_bits(0x3f800000u));
        const tb_lanes v316 = tb_lanes_mul_f(v314, v314);
        const tb_lanes v317 = tb_lanes_mul_f(v315, v315);
        const tb_lanes v318 = tb_lanes_add_f(v316, v317);
        const tb_lanes v319 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v318);
        const tb_lanes v323 = tb_lanes_max_f(v319, tb_lanes_bits(0x0u));
        const tb_lanes v324 = tb_lanes_min_f(v323, tb_lanes_bits(0x3f800000u));
        const tb_lanes v325 = tb_lanes_sqrt_f(v324);
        x218 = v314;
        x219 = v315;
        x220 = v325;
        const tb_lanes v330 = tb_lanes_mul_f(v314, v328);
        const tb_lanes v331 = tb_lanes_mul_f(v315, v328);
        x218 = v330;
        x219 = v331;
        if (tb_lanes_any(v337))
        {
            const tb_lanes4 v347 = tb_soft_sample(&context->slots[6], &context->slots[1], in[18], in[19], v346);
            const tb_lanes v362 = tb_lanes_mul_f(v347.part[0], tb_lanes_bits(0x40000000u));
            const tb_lanes v363 = tb_lanes_mul_f(v347.part[1], tb_lanes_bits(0x40000000u));
            const tb_lanes v364 = tb_lanes_sub_f(v362, tb_lanes_bits(0x3f800000u));
            const tb_lanes v365 = tb_lanes_sub_f(v363, tb_lanes_bits(0x3f800000u));
            const tb_lanes v366 = tb_lanes_mul_f(v364, v364);
            const tb_lanes v367 = tb_lanes_mul_f(v365, v365);
            const tb_lanes v368 = tb_lanes_add_f(v366, v367);
            const tb_lanes v369 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v368);
            const tb_lanes v373 = tb_lanes_max_f(v369, tb_lanes_bits(0x0u));
            const tb_lanes v374 = tb_lanes_min_f(v373, tb_lanes_bits(0x3f800000u));
            const tb_lanes v375 = tb_lanes_sqrt_f(v374);
            const tb_lanes v380 = tb_lanes_mul_f(v364, v379);
            const tb_lanes v381 = tb_lanes_mul_f(v365, v379);
            const tb_lanes v382 = tb_lanes_add_f(v330, v380);
            const tb_lanes v383 = tb_lanes_add_f(v331, v381);
            const tb_lanes v384 = tb_lanes_mul_f(v325, v375);
            x218 = v382;
            x219 = v383;
            x220 = v384;
        }
        const tb_lanes v386 = tb_lanes_mul_f(in[7], in[7]);
        const tb_lanes v387 = tb_lanes_mul_f(in[8], in[8]);
        const tb_lanes v388 = tb_lanes_add_f(v386, v387);
        const tb_lanes v389 = tb_lanes_mul_f(in[9], in[9]);
        const tb_lanes v390 = tb_lanes_add_f(v388, v389);
        const tb_lanes v391 = tb_lanes_rsqrt_f(v390);
        const tb_lanes v392 = tb_lanes_mul_f(in[7], v391);
        const tb_lanes v393 = tb_lanes_mul_f(in[8], v391);
        const tb_lanes v394 = tb_lanes_mul_f(in[9], v391);
        x225 = v392;
        x226 = v393;
        x227 = v394;
        x228 = v400;
        if (tb_lanes_any(v400))
        {
            const tb_lanes v413 = tb_lanes_and(in[20], tb_lanes_bits(0x1u));
            const tb_lanes v416 = tb_lanes_eq_i(v413, v415);
            x228 = v416;
        }
        const tb_lanes v418 = x228;
        const tb_lanes v419 = tb_lanes_neg_f(v392);
        const tb_lanes v420 = tb_lanes_neg_f(v393);
        const tb_lanes v421 = tb_lanes_neg_f(v394);
        const tb_lanes v422 = tb_lanes_select(v418, v419, v392);
        x225 = v422;
        const tb_lanes v423 = tb_lanes_select(v418, v420, v393);
        x226 = v423;
        const tb_lanes v424 = tb_lanes_select(v418, v421, v394);
        x227 = v424;
        const tb_lanes4 v430 = tb_soft_sample(&context->slots[3], &context->slots[1], in[10], in[11], v429);
        const tb_lanes v438 = tb_lanes_max_f(v108, tb_lanes_bits(0x0u));
        const tb_lanes v439 = tb_lanes_min_f(v438, tb_lanes_bits(0x3f800000u));
        const tb_lanes v443 = tb_lanes_max_f(v109, tb_lanes_bits(0x0u));
        const tb_lanes v444 = tb_lanes_min_f(v443, tb_lanes_bits(0x3f800000u));
        const tb_lanes v448 = tb_lanes_max_f(v110, tb_lanes_bits(0x0u));
        const tb_lanes v449 = tb_lanes_min_f(v448, tb_lanes_bits(0x3f800000u));
        const tb_lanes v455 = x225;
        const tb_lanes v456 = x226;
        const tb_lanes v457 = x227;
        const tb_lanes v458 = x218;
        const tb_lanes v459 = x219;
        const tb_lanes v460 = x220;
        const tb_lanes v507 = tb_lanes_ddx_f(in[4]);
        const tb_lanes v508 = tb_lanes_ddx_f(in[5]);
        const tb_lanes v509 = tb_lanes_ddx_f(in[6]);
        const tb_lanes v510 = tb_lanes_ddy_f(in[4]);
        const tb_lanes v511 = tb_lanes_ddy_f(in[5]);
        const tb_lanes v512 = tb_lanes_ddy_f(in[6]);
        const tb_lanes v513 = tb_lanes_ddx_f(in[10]);
        const tb_lanes v514 = tb_lanes_ddx_f(in[11]);
        const tb_lanes v515 = tb_lanes_ddy_f(in[10]);
        const tb_lanes v516 = tb_lanes_ddy_f(in[11]);
        const tb_lanes v517 = tb_lanes_mul_f(v511, v457);
        const tb_lanes v518 = tb_lanes_mul_f(v512, v456);
        const tb_lanes v519 = tb_lanes_sub_f(v517, v518);
        const tb_lanes v520 = tb_lanes_mul_f(v512, v455);
        const tb_lanes v521 = tb_lanes_mul_f(v510, v457);
        const tb_lanes v522 = tb_lanes_sub_f(v520, v521);
        const tb_lanes v523 = tb_lanes_mul_f(v510, v456);
        const tb_lanes v524 = tb_lanes_mul_f(v511, v455);
        const tb_lanes v525 = tb_lanes_sub_f(v523, v524);
        const tb_lanes v526 = tb_lanes_mul_f(v456, v509);
        const tb_lanes v527 = tb_lanes_mul_f(v457, v508);
        const tb_lanes v528 = tb_lanes_sub_f(v526, v527);
        const tb_lanes v529 = tb_lanes_mul_f(v457, v507);
        const tb_lanes v530 = tb_lanes_mul_f(v455, v509);
        const tb_lanes v531 = tb_lanes_sub_f(v529, v530);
        const tb_lanes v532 = tb_lanes_mul_f(v455, v508);
        const tb_lanes v533 = tb_lanes_mul_f(v456, v507);
        const tb_lanes v534 = tb_lanes_sub_f(v532, v533);
        const tb_lanes v535 = tb_lanes_mul_f(v519, v513);
        const tb_lanes v536 = tb_lanes_mul_f(v522, v513);
        const tb_lanes v537 = tb_lanes_mul_f(v525, v513);
        const tb_lanes v538 = tb_lanes_mul_f(v528, v515);
        const tb_lanes v539 = tb_lanes_mul_f(v531, v515);
        const tb_lanes v540 = tb_lanes_mul_f(v534, v515);
        const tb_lanes v541 = tb_lanes_add_f(v535, v538);
        const tb_lanes v542 = tb_lanes_add_f(v536, v539);
        const tb_lanes v543 = tb_lanes_add_f(v537, v540);
        const tb_lanes v544 = tb_lanes_mul_f(v519, v514);
        const tb_lanes v545 = tb_lanes_mul_f(v522, v514);
        const tb_lanes v546 = tb_lanes_mul_f(v525, v514);
        const tb_lanes v547 = tb_lanes_mul_f(v528, v516);
        const tb_lanes v548 = tb_lanes_mul_f(v531, v516);
        const tb_lanes v549 = tb_lanes_mul_f(v534, v516);
        const tb_lanes v550 = tb_lanes_add_f(v544, v547);
        const tb_lanes v551 = tb_lanes_add_f(v545, v548);
        const tb_lanes v552 = tb_lanes_add_f(v546, v549);
        const tb_lanes v553 = tb_lanes_mul_f(v541, v541);
        const tb_lanes v554 = tb_lanes_mul_f(v542, v542);
        const tb_lanes v555 = tb_lanes_add_f(v553, v554);
        const tb_lanes v556 = tb_lanes_mul_f(v543, v543);
        const tb_lanes v557 = tb_lanes_add_f(v555, v556);
        const tb_lanes v558 = tb_lanes_mul_f(v550, v550);
        const tb_lanes v559 = tb_lanes_mul_f(v551, v551);
        const tb_lanes v560 = tb_lanes_add_f(v558, v559);
        const tb_lanes v561 = tb_lanes_mul_f(v552, v552);
        const tb_lanes v562 = tb_lanes_add_f(v560, v561);
        const tb_lanes v563 = tb_lanes_max_f(v557, v562);
        const tb_lanes v564 = tb_lanes_mul_f(v508, v512);
        const tb_lanes v565 = tb_lanes_mul_f(v509, v511);
        const tb_lanes v566 = tb_lanes_sub_f(v564, v565);
        const tb_lanes v567 = tb_lanes_mul_f(v509, v510);
        const tb_lanes v568 = tb_lanes_mul_f(v507, v512);
        const tb_lanes v569 = tb_lanes_sub_f(v567, v568);
        const tb_lanes v570 = tb_lanes_mul_f(v507, v511);
        const tb_lanes v571 = tb_lanes_mul_f(v508, v510);
        const tb_lanes v572 = tb_lanes_sub_f(v570, v571);
        const tb_lanes v573 = tb_lanes_mul_f(v566, v455);
        const tb_lanes v574 = tb_lanes_mul_f(v569, v456);
        const tb_lanes v575 = tb_lanes_add_f(v573, v574);
        const tb_lanes v576 = tb_lanes_mul_f(v572, v457);
        const tb_lanes v577 = tb_lanes_add_f(v575, v576);
        const tb_lanes v578 = tb_lanes_lt_f(v577, tb_lanes_bits(0x0u));
        const tb_lanes v579 = tb_lanes_select(v578, tb_lanes_bits(0xbf800000u), tb_lanes_bits(0x3f800000u));
        const tb_lanes v580 = tb_lanes_max_f(v563, tb_lanes_bits(0x1e3ce508u));
        const tb_lanes v581 = tb_lanes_rsqrt_f(v580);
        const tb_lanes v582 = tb_lanes_mul_f(v581, v579);
        const tb_lanes v583 = tb_lanes_mul_f(v458, v582);
        const tb_lanes v584 = tb_lanes_mul_f(v541, v583);
        const tb_lanes v585 = tb_lanes_mul_f(v542, v583);
        const tb_lanes v586 = tb_lanes_mul_f(v543, v583);
        const tb_lanes v587 = tb_lanes_mul_f(v459, v582);
        const tb_lanes v588 = tb_lanes_mul_f(v550, v587);
        const tb_lanes v589 = tb_lanes_mul_f(v551, v587);
        const tb_lanes v590 = tb_lanes_mul_f(v552, v587);
        const tb_lanes v591 = tb_lanes_sub_f(v584, v588);
        const tb_lanes v592 = tb_lanes_sub_f(v585, v589);
        const tb_lanes v593 = tb_lanes_sub_f(v586, v590);
        const tb_lanes v594 = tb_lanes_mul_f(v455, v460);
        const tb_lanes v595 = tb_lanes_mul_f(v456, v460);
        const tb_lanes v596 = tb_lanes_mul_f(v457, v460);
        const tb_lanes v597 = tb_lanes_add_f(v591, v594);
        const tb_lanes v598 = tb_lanes_add_f(v592, v595);
        const tb_lanes v599 = tb_lanes_add_f(v593, v596);
        const tb_lanes v600 = tb_lanes_mul_f(v597, v597);
        const tb_lanes v601 = tb_lanes_mul_f(v598, v598);
        const tb_lanes v602 = tb_lanes_add_f(v600, v601);
        const tb_lanes v603 = tb_lanes_mul_f(v599, v599);
        const tb_lanes v604 = tb_lanes_add_f(v602, v603);
        const tb_lanes v605 = tb_lanes_rsqrt_f(v604);
        const tb_lanes v606 = tb_lanes_mul_f(v597, v605);
        const tb_lanes v607 = tb_lanes_mul_f(v598, v605);
        const tb_lanes v608 = tb_lanes_mul_f(v599, v605);
        const tb_lanes v613 = tb_lanes_mul_f(v430.part[2], v610);
        const tb_lanes v617 = tb_lanes_max_f(v613, tb_lanes_bits(0x0u));
        const tb_lanes v618 = tb_lanes_min_f(v617, tb_lanes_bits(0x3f800000u));
        const tb_lanes v623 = tb_lanes_mul_f(v430.part[1], v619);
        const tb_lanes v627 = tb_lanes_max_f(v623, tb_lanes_bits(0x0u));
        const tb_lanes v628 = tb_lanes_min_f(v627, tb_lanes_bits(0x3f800000u));
        const tb_lanes4 v637 = tb_soft_sample(&context->slots[4], &context->slots[1], in[10], in[11], v636);
        const tb_lanes v642 = tb_lanes_sub_f(v637.part[0], tb_lanes_bits(0x3f800000u));
        const tb_lanes v643 = tb_lanes_mul_f(v629, v642);
        const tb_lanes v644 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v643);
        const tb_lanes v648 = tb_lanes_max_f(v644, tb_lanes_bits(0x0u));
        const tb_lanes v649 = tb_lanes_min_f(v648, tb_lanes_bits(0x3f800000u));
        const tb_lanes4 v654 = tb_soft_sample(&context->slots[5], &context->slots[1], in[10], in[11], v653);
        const tb_lanes v663 = tb_lanes_mul_f(v654.part[0], v659);
        const tb_lanes v664 = tb_lanes_mul_f(v654.part[1], v660);
        const tb_lanes v665 = tb_lanes_mul_f(v654.part[2], v661);
        x687 = tb_lanes_bits(0u);
        const tb_lanes v696 = tb_lanes_abs_f(v606);
        const tb_lanes v697 = tb_lanes_abs_f(v607);
        const tb_lanes v698 = tb_lanes_add_f(v696, v697);
        const tb_lanes v699 = tb_lanes_abs_f(v608);
        const tb_lanes v700 = tb_lanes_add_f(v698, v699);
        const tb_lanes v701 = tb_lanes_div_f(v606, v700);
        const tb_lanes v702 = tb_lanes_div_f(v607, v700);
        const tb_lanes v703 = tb_lanes_le_f(tb_lanes_bits(0x0u), v608);
        const tb_lanes v704 = x685;
        const tb_lanes v705 = tb_lanes_select(v703, v701, v704);
        x685 = v705;
        const tb_lanes v706 = x686;
        const tb_lanes v707 = tb_lanes_select(v703, v702, v706);
        x686 = v707;
        x687 = tb_lanes_or(x687, v703);
        const tb_lanes v709 = tb_lanes_not(x687);
        if (tb_lanes_any(v709))
        {
            const tb_lanes v710 = tb_lanes_le_f(tb_lanes_bits(0x0u), v701);
            const tb_lanes v711 = tb_lanes_select(v710, tb_lanes_bits(0x3f800000u), tb_lanes_bits(0xbf800000u));
            const tb_lanes v712 = tb_lanes_le_f(tb_lanes_bits(0x0u), v702);
            const tb_lanes v713 = tb_lanes_select(v712, tb_lanes_bits(0x3f800000u), tb_lanes_bits(0xbf800000u));
            const tb_lanes v714 = x683;
            const tb_lanes v715 = tb_lanes_select(v709, v711, v714);
            x683 = v715;
            const tb_lanes v716 = x684;
            const tb_lanes v717 = tb_lanes_select(v709, v713, v716);
            x684 = v717;
            const tb_lanes v718 = tb_lanes_abs_f(v702);
            const tb_lanes v719 = tb_lanes_abs_f(v701);
            const tb_lanes v720 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v718);
            const tb_lanes v721 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v719);
            const tb_lanes v722 = tb_lanes_mul_f(v720, v715);
            const tb_lanes v723 = tb_lanes_mul_f(v721, v717);
            const tb_lanes v724 = x685;
            const tb_lanes v725 = tb_lanes_select(v709, v722, v724);
            x685 = v725;
            const tb_lanes v726 = x686;
            const tb_lanes v727 = tb_lanes_select(v709, v723, v726);
            x686 = v727;
            x687 = tb_lanes_or(x687, v709);
        }
        const tb_lanes v728 = x685;
        const tb_lanes v729 = x686;
        x744 = tb_lanes_bits(0u);
        const tb_lanes v752 = tb_lanes_le_f(in[17], tb_lanes_bits(0x0u));
        const tb_lanes v753 = x742;
        const tb_lanes v754 = tb_lanes_select(v752, tb_lanes_bits(0x40000000u), v753);
        x742 = v754;
        const tb_lanes v755 = x743;
        const tb_lanes v756 = tb_lanes_select(v752, tb_lanes_bits(0x40000000u), v755);
        x743 = v756;
        x744 = tb_lanes_or(x744, v752);
        const tb_lanes v758 = tb_lanes_not(x744);
        if (tb_lanes_any(v758))
        {
            const tb_lanes v759 = tb_lanes_div_f(in[15], in[17]);
            const tb_lanes v760 = tb_lanes_div_f(in[16], in[17]);
            const tb_lanes v761 = tb_lanes_div_f(in[12], in[14]);
            const tb_lanes v762 = tb_lanes_div_f(in[13], in[14]);
            const tb_lanes v763 = tb_lanes_sub_f(v759, v761);
            const tb_lanes v764 = tb_lanes_sub_f(v760, v762);
            const tb_lanes v765 = x740;
            const tb_lanes v766 = tb_lanes_select(v758, v763, v765);
            x740 = v766;
            const tb_lanes v767 = x741;
            const tb_lanes v768 = tb_lanes_select(v758, v764, v767);
            x741 = v768;
            const tb_lanes v769 = tb_lanes_mul_f(v766, tb_lanes_bits(0x3f000000u));
            const tb_lanes v770 = tb_lanes_mul_f(v768, tb_lanes_bits(0xbf000000u));
            const tb_lanes v772 = tb_lanes_max_f(v769, tb_lanes_bits(0xc0000000u));
            const tb_lanes v773 = tb_lanes_min_f(v772, tb_lanes_bits(0x40000000u));
            const tb_lanes v775 = tb_lanes_max_f(v770, tb_lanes_bits(0xc0000000u));
            const tb_lanes v776 = tb_lanes_min_f(v775, tb_lanes_bits(0x40000000u));
            const tb_lanes v777 = x742;
            const tb_lanes v778 = tb_lanes_select(v758, v773, v777);
            x742 = v778;
            const tb_lanes v779 = x743;
            const tb_lanes v780 = tb_lanes_select(v758, v776, v779);
            x743 = v780;
            x744 = tb_lanes_or(x744, v758);
        }
        const tb_lanes v781 = x742;
        const tb_lanes v782 = x743;
        out[0] = v439;
        out[1] = v444;
        out[2] = v449;
        out[3] = v677;
        out[4] = v728;
        out[5] = v729;
        out[6] = v618;
        out[7] = v628;
        out[8] = v649;
        out[9] = v733;
        out[10] = v663;
        out[11] = v664;
        out[12] = v665;
        out[13] = tb_lanes_bits(0x3f800000u);
        out[14] = v781;
        out[15] = v782;
        in += 21;
        out += 16;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 8, tb_soft_outputs, 5,
    tb_soft_slots, 7, 21, 16, true, false};
/* coverage-on */
