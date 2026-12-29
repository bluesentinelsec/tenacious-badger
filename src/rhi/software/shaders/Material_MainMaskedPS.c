/* clang-format off */
/* MainMaskedPS of /Engine/Private/Material.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Material_MainMaskedPS
#define TB_SOFT_HASH UINT64_C(0x7f055e6e538a2375)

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
    const tb_lanes v351 = tb_soft_constant(context, 1, 220);
    const tb_lanes v365 = tb_soft_constant(context, 1, 152);
    const tb_lanes v371 = tb_soft_constant(context, 1, 232);
    const tb_lanes v373 = tb_lanes_and(v371, tb_lanes_bits(0x4u));
    const tb_lanes v374 = tb_lanes_ne_i(v373, tb_lanes_bits(0x0u));
    const tb_lanes v383 = tb_soft_constant(context, 1, 220);
    const tb_lanes v398 = tb_soft_constant(context, 1, 332);
    const tb_lanes v416 = tb_soft_constant(context, 1, 232);
    const tb_lanes v418 = tb_lanes_and(v416, tb_lanes_bits(0x1u));
    const tb_lanes v419 = tb_lanes_ne_i(v418, tb_lanes_bits(0x0u));
    const tb_lanes v427 = tb_soft_constant(context, 1, 232);
    const tb_lanes v429 = tb_lanes_and(v427, tb_lanes_bits(0x2u));
    const tb_lanes v430 = tb_lanes_ne_i(v429, tb_lanes_bits(0x0u));
    const tb_lanes v434 = tb_lanes_and(v430, tb_lanes_bits(0x1u));
    const tb_lanes v448 = tb_soft_constant(context, 1, 220);
    const tb_lanes v629 = tb_soft_constant(context, 1, 148);
    const tb_lanes v638 = tb_soft_constant(context, 1, 144);
    const tb_lanes v648 = tb_soft_constant(context, 1, 208);
    const tb_lanes v655 = tb_soft_constant(context, 1, 220);
    const tb_lanes v672 = tb_soft_constant(context, 1, 220);
    const tb_lanes v678 = tb_soft_constant(context, 1, 192);
    const tb_lanes v679 = tb_soft_constant(context, 1, 196);
    const tb_lanes v680 = tb_soft_constant(context, 1, 200);
    const tb_lanes v692 = tb_soft_constant(context, 1, 232);
    const tb_lanes v694 = tb_lanes_and(v692, tb_lanes_bits(0x10u));
    const tb_lanes v695 = tb_lanes_ne_i(v694, tb_lanes_bits(0x0u));
    const tb_lanes v696 = tb_lanes_select(v695, tb_lanes_bits(0x0u), tb_lanes_bits(0x3f800000u));
    const tb_lanes v752 = tb_soft_constant(context, 1, 156);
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
        tb_lanes x702 = tb_lanes_bits(0u);
        tb_lanes x703 = tb_lanes_bits(0u);
        tb_lanes x704 = tb_lanes_bits(0u);
        tb_lanes x705 = tb_lanes_bits(0u);
        tb_lanes x706 = tb_lanes_bits(0u);
        tb_lanes x759 = tb_lanes_bits(0u);
        tb_lanes x760 = tb_lanes_bits(0u);
        tb_lanes x761 = tb_lanes_bits(0u);
        tb_lanes x762 = tb_lanes_bits(0u);
        tb_lanes x763 = tb_lanes_bits(0u);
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
        const tb_lanes4 v352 = tb_soft_sample(&context->slots[2], &context->slots[1], in[10], in[11], v351);
        const tb_lanes v357 = tb_lanes_mul_f(v352.part[0], tb_lanes_bits(0x40000000u));
        const tb_lanes v358 = tb_lanes_mul_f(v352.part[1], tb_lanes_bits(0x40000000u));
        const tb_lanes v359 = tb_lanes_mul_f(v352.part[2], tb_lanes_bits(0x40000000u));
        const tb_lanes v360 = tb_lanes_sub_f(v357, tb_lanes_bits(0x3f800000u));
        const tb_lanes v361 = tb_lanes_sub_f(v358, tb_lanes_bits(0x3f800000u));
        const tb_lanes v362 = tb_lanes_sub_f(v359, tb_lanes_bits(0x3f800000u));
        x269 = v360;
        x270 = v361;
        x271 = v362;
        const tb_lanes v367 = tb_lanes_mul_f(v360, v365);
        const tb_lanes v368 = tb_lanes_mul_f(v361, v365);
        x269 = v367;
        x270 = v368;
        if (tb_lanes_any(v374))
        {
            const tb_lanes4 v384 = tb_soft_sample(&context->slots[6], &context->slots[1], in[18], in[19], v383);
            const tb_lanes v389 = tb_lanes_mul_f(v384.part[0], tb_lanes_bits(0x40000000u));
            const tb_lanes v390 = tb_lanes_mul_f(v384.part[1], tb_lanes_bits(0x40000000u));
            const tb_lanes v391 = tb_lanes_mul_f(v384.part[2], tb_lanes_bits(0x40000000u));
            const tb_lanes v392 = tb_lanes_sub_f(v389, tb_lanes_bits(0x3f800000u));
            const tb_lanes v393 = tb_lanes_sub_f(v390, tb_lanes_bits(0x3f800000u));
            const tb_lanes v394 = tb_lanes_sub_f(v391, tb_lanes_bits(0x3f800000u));
            const tb_lanes v399 = tb_lanes_mul_f(v392, v398);
            const tb_lanes v400 = tb_lanes_mul_f(v393, v398);
            const tb_lanes v401 = tb_lanes_add_f(v367, v399);
            const tb_lanes v402 = tb_lanes_add_f(v368, v400);
            const tb_lanes v403 = tb_lanes_mul_f(v362, v394);
            x269 = v401;
            x270 = v402;
            x271 = v403;
        }
        const tb_lanes v405 = tb_lanes_mul_f(in[7], in[7]);
        const tb_lanes v406 = tb_lanes_mul_f(in[8], in[8]);
        const tb_lanes v407 = tb_lanes_add_f(v405, v406);
        const tb_lanes v408 = tb_lanes_mul_f(in[9], in[9]);
        const tb_lanes v409 = tb_lanes_add_f(v407, v408);
        const tb_lanes v410 = tb_lanes_rsqrt_f(v409);
        const tb_lanes v411 = tb_lanes_mul_f(in[7], v410);
        const tb_lanes v412 = tb_lanes_mul_f(in[8], v410);
        const tb_lanes v413 = tb_lanes_mul_f(in[9], v410);
        x276 = v411;
        x277 = v412;
        x278 = v413;
        x279 = v419;
        if (tb_lanes_any(v419))
        {
            const tb_lanes v432 = tb_lanes_and(in[20], tb_lanes_bits(0x1u));
            const tb_lanes v435 = tb_lanes_eq_i(v432, v434);
            x279 = v435;
        }
        const tb_lanes v437 = x279;
        const tb_lanes v438 = tb_lanes_neg_f(v411);
        const tb_lanes v439 = tb_lanes_neg_f(v412);
        const tb_lanes v440 = tb_lanes_neg_f(v413);
        const tb_lanes v441 = tb_lanes_select(v437, v438, v411);
        x276 = v441;
        const tb_lanes v442 = tb_lanes_select(v437, v439, v412);
        x277 = v442;
        const tb_lanes v443 = tb_lanes_select(v437, v440, v413);
        x278 = v443;
        const tb_lanes4 v449 = tb_soft_sample(&context->slots[3], &context->slots[1], in[10], in[11], v448);
        const tb_lanes v457 = tb_lanes_max_f(v116, tb_lanes_bits(0x0u));
        const tb_lanes v458 = tb_lanes_min_f(v457, tb_lanes_bits(0x3f800000u));
        const tb_lanes v462 = tb_lanes_max_f(v117, tb_lanes_bits(0x0u));
        const tb_lanes v463 = tb_lanes_min_f(v462, tb_lanes_bits(0x3f800000u));
        const tb_lanes v467 = tb_lanes_max_f(v118, tb_lanes_bits(0x0u));
        const tb_lanes v468 = tb_lanes_min_f(v467, tb_lanes_bits(0x3f800000u));
        const tb_lanes v474 = x276;
        const tb_lanes v475 = x277;
        const tb_lanes v476 = x278;
        const tb_lanes v477 = x269;
        const tb_lanes v478 = x270;
        const tb_lanes v479 = x271;
        const tb_lanes v526 = tb_lanes_ddx_f(in[4]);
        const tb_lanes v527 = tb_lanes_ddx_f(in[5]);
        const tb_lanes v528 = tb_lanes_ddx_f(in[6]);
        const tb_lanes v529 = tb_lanes_ddy_f(in[4]);
        const tb_lanes v530 = tb_lanes_ddy_f(in[5]);
        const tb_lanes v531 = tb_lanes_ddy_f(in[6]);
        const tb_lanes v532 = tb_lanes_ddx_f(in[10]);
        const tb_lanes v533 = tb_lanes_ddx_f(in[11]);
        const tb_lanes v534 = tb_lanes_ddy_f(in[10]);
        const tb_lanes v535 = tb_lanes_ddy_f(in[11]);
        const tb_lanes v536 = tb_lanes_mul_f(v530, v476);
        const tb_lanes v537 = tb_lanes_mul_f(v531, v475);
        const tb_lanes v538 = tb_lanes_sub_f(v536, v537);
        const tb_lanes v539 = tb_lanes_mul_f(v531, v474);
        const tb_lanes v540 = tb_lanes_mul_f(v529, v476);
        const tb_lanes v541 = tb_lanes_sub_f(v539, v540);
        const tb_lanes v542 = tb_lanes_mul_f(v529, v475);
        const tb_lanes v543 = tb_lanes_mul_f(v530, v474);
        const tb_lanes v544 = tb_lanes_sub_f(v542, v543);
        const tb_lanes v545 = tb_lanes_mul_f(v475, v528);
        const tb_lanes v546 = tb_lanes_mul_f(v476, v527);
        const tb_lanes v547 = tb_lanes_sub_f(v545, v546);
        const tb_lanes v548 = tb_lanes_mul_f(v476, v526);
        const tb_lanes v549 = tb_lanes_mul_f(v474, v528);
        const tb_lanes v550 = tb_lanes_sub_f(v548, v549);
        const tb_lanes v551 = tb_lanes_mul_f(v474, v527);
        const tb_lanes v552 = tb_lanes_mul_f(v475, v526);
        const tb_lanes v553 = tb_lanes_sub_f(v551, v552);
        const tb_lanes v554 = tb_lanes_mul_f(v538, v532);
        const tb_lanes v555 = tb_lanes_mul_f(v541, v532);
        const tb_lanes v556 = tb_lanes_mul_f(v544, v532);
        const tb_lanes v557 = tb_lanes_mul_f(v547, v534);
        const tb_lanes v558 = tb_lanes_mul_f(v550, v534);
        const tb_lanes v559 = tb_lanes_mul_f(v553, v534);
        const tb_lanes v560 = tb_lanes_add_f(v554, v557);
        const tb_lanes v561 = tb_lanes_add_f(v555, v558);
        const tb_lanes v562 = tb_lanes_add_f(v556, v559);
        const tb_lanes v563 = tb_lanes_mul_f(v538, v533);
        const tb_lanes v564 = tb_lanes_mul_f(v541, v533);
        const tb_lanes v565 = tb_lanes_mul_f(v544, v533);
        const tb_lanes v566 = tb_lanes_mul_f(v547, v535);
        const tb_lanes v567 = tb_lanes_mul_f(v550, v535);
        const tb_lanes v568 = tb_lanes_mul_f(v553, v535);
        const tb_lanes v569 = tb_lanes_add_f(v563, v566);
        const tb_lanes v570 = tb_lanes_add_f(v564, v567);
        const tb_lanes v571 = tb_lanes_add_f(v565, v568);
        const tb_lanes v572 = tb_lanes_mul_f(v560, v560);
        const tb_lanes v573 = tb_lanes_mul_f(v561, v561);
        const tb_lanes v574 = tb_lanes_add_f(v572, v573);
        const tb_lanes v575 = tb_lanes_mul_f(v562, v562);
        const tb_lanes v576 = tb_lanes_add_f(v574, v575);
        const tb_lanes v577 = tb_lanes_mul_f(v569, v569);
        const tb_lanes v578 = tb_lanes_mul_f(v570, v570);
        const tb_lanes v579 = tb_lanes_add_f(v577, v578);
        const tb_lanes v580 = tb_lanes_mul_f(v571, v571);
        const tb_lanes v581 = tb_lanes_add_f(v579, v580);
        const tb_lanes v582 = tb_lanes_max_f(v576, v581);
        const tb_lanes v583 = tb_lanes_mul_f(v527, v531);
        const tb_lanes v584 = tb_lanes_mul_f(v528, v530);
        const tb_lanes v585 = tb_lanes_sub_f(v583, v584);
        const tb_lanes v586 = tb_lanes_mul_f(v528, v529);
        const tb_lanes v587 = tb_lanes_mul_f(v526, v531);
        const tb_lanes v588 = tb_lanes_sub_f(v586, v587);
        const tb_lanes v589 = tb_lanes_mul_f(v526, v530);
        const tb_lanes v590 = tb_lanes_mul_f(v527, v529);
        const tb_lanes v591 = tb_lanes_sub_f(v589, v590);
        const tb_lanes v592 = tb_lanes_mul_f(v585, v474);
        const tb_lanes v593 = tb_lanes_mul_f(v588, v475);
        const tb_lanes v594 = tb_lanes_add_f(v592, v593);
        const tb_lanes v595 = tb_lanes_mul_f(v591, v476);
        const tb_lanes v596 = tb_lanes_add_f(v594, v595);
        const tb_lanes v597 = tb_lanes_lt_f(v596, tb_lanes_bits(0x0u));
        const tb_lanes v598 = tb_lanes_select(v597, tb_lanes_bits(0xbf800000u), tb_lanes_bits(0x3f800000u));
        const tb_lanes v599 = tb_lanes_max_f(v582, tb_lanes_bits(0x1e3ce508u));
        const tb_lanes v600 = tb_lanes_rsqrt_f(v599);
        const tb_lanes v601 = tb_lanes_mul_f(v600, v598);
        const tb_lanes v602 = tb_lanes_mul_f(v477, v601);
        const tb_lanes v603 = tb_lanes_mul_f(v560, v602);
        const tb_lanes v604 = tb_lanes_mul_f(v561, v602);
        const tb_lanes v605 = tb_lanes_mul_f(v562, v602);
        const tb_lanes v606 = tb_lanes_mul_f(v478, v601);
        const tb_lanes v607 = tb_lanes_mul_f(v569, v606);
        const tb_lanes v608 = tb_lanes_mul_f(v570, v606);
        const tb_lanes v609 = tb_lanes_mul_f(v571, v606);
        const tb_lanes v610 = tb_lanes_sub_f(v603, v607);
        const tb_lanes v611 = tb_lanes_sub_f(v604, v608);
        const tb_lanes v612 = tb_lanes_sub_f(v605, v609);
        const tb_lanes v613 = tb_lanes_mul_f(v474, v479);
        const tb_lanes v614 = tb_lanes_mul_f(v475, v479);
        const tb_lanes v615 = tb_lanes_mul_f(v476, v479);
        const tb_lanes v616 = tb_lanes_add_f(v610, v613);
        const tb_lanes v617 = tb_lanes_add_f(v611, v614);
        const tb_lanes v618 = tb_lanes_add_f(v612, v615);
        const tb_lanes v619 = tb_lanes_mul_f(v616, v616);
        const tb_lanes v620 = tb_lanes_mul_f(v617, v617);
        const tb_lanes v621 = tb_lanes_add_f(v619, v620);
        const tb_lanes v622 = tb_lanes_mul_f(v618, v618);
        const tb_lanes v623 = tb_lanes_add_f(v621, v622);
        const tb_lanes v624 = tb_lanes_rsqrt_f(v623);
        const tb_lanes v625 = tb_lanes_mul_f(v616, v624);
        const tb_lanes v626 = tb_lanes_mul_f(v617, v624);
        const tb_lanes v627 = tb_lanes_mul_f(v618, v624);
        const tb_lanes v632 = tb_lanes_mul_f(v449.part[2], v629);
        const tb_lanes v636 = tb_lanes_max_f(v632, tb_lanes_bits(0x0u));
        const tb_lanes v637 = tb_lanes_min_f(v636, tb_lanes_bits(0x3f800000u));
        const tb_lanes v642 = tb_lanes_mul_f(v449.part[1], v638);
        const tb_lanes v646 = tb_lanes_max_f(v642, tb_lanes_bits(0x0u));
        const tb_lanes v647 = tb_lanes_min_f(v646, tb_lanes_bits(0x3f800000u));
        const tb_lanes4 v656 = tb_soft_sample(&context->slots[4], &context->slots[1], in[10], in[11], v655);
        const tb_lanes v661 = tb_lanes_sub_f(v656.part[0], tb_lanes_bits(0x3f800000u));
        const tb_lanes v662 = tb_lanes_mul_f(v648, v661);
        const tb_lanes v663 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v662);
        const tb_lanes v667 = tb_lanes_max_f(v663, tb_lanes_bits(0x0u));
        const tb_lanes v668 = tb_lanes_min_f(v667, tb_lanes_bits(0x3f800000u));
        const tb_lanes4 v673 = tb_soft_sample(&context->slots[5], &context->slots[1], in[10], in[11], v672);
        const tb_lanes v682 = tb_lanes_mul_f(v673.part[0], v678);
        const tb_lanes v683 = tb_lanes_mul_f(v673.part[1], v679);
        const tb_lanes v684 = tb_lanes_mul_f(v673.part[2], v680);
        x706 = tb_lanes_bits(0u);
        const tb_lanes v715 = tb_lanes_abs_f(v625);
        const tb_lanes v716 = tb_lanes_abs_f(v626);
        const tb_lanes v717 = tb_lanes_add_f(v715, v716);
        const tb_lanes v718 = tb_lanes_abs_f(v627);
        const tb_lanes v719 = tb_lanes_add_f(v717, v718);
        const tb_lanes v720 = tb_lanes_div_f(v625, v719);
        const tb_lanes v721 = tb_lanes_div_f(v626, v719);
        const tb_lanes v722 = tb_lanes_le_f(tb_lanes_bits(0x0u), v627);
        const tb_lanes v723 = x704;
        const tb_lanes v724 = tb_lanes_select(v722, v720, v723);
        x704 = v724;
        const tb_lanes v725 = x705;
        const tb_lanes v726 = tb_lanes_select(v722, v721, v725);
        x705 = v726;
        x706 = tb_lanes_or(x706, v722);
        const tb_lanes v728 = tb_lanes_not(x706);
        if (tb_lanes_any(v728))
        {
            const tb_lanes v729 = tb_lanes_le_f(tb_lanes_bits(0x0u), v720);
            const tb_lanes v730 = tb_lanes_select(v729, tb_lanes_bits(0x3f800000u), tb_lanes_bits(0xbf800000u));
            const tb_lanes v731 = tb_lanes_le_f(tb_lanes_bits(0x0u), v721);
            const tb_lanes v732 = tb_lanes_select(v731, tb_lanes_bits(0x3f800000u), tb_lanes_bits(0xbf800000u));
            const tb_lanes v733 = x702;
            const tb_lanes v734 = tb_lanes_select(v728, v730, v733);
            x702 = v734;
            const tb_lanes v735 = x703;
            const tb_lanes v736 = tb_lanes_select(v728, v732, v735);
            x703 = v736;
            const tb_lanes v737 = tb_lanes_abs_f(v721);
            const tb_lanes v738 = tb_lanes_abs_f(v720);
            const tb_lanes v739 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v737);
            const tb_lanes v740 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v738);
            const tb_lanes v741 = tb_lanes_mul_f(v739, v734);
            const tb_lanes v742 = tb_lanes_mul_f(v740, v736);
            const tb_lanes v743 = x704;
            const tb_lanes v744 = tb_lanes_select(v728, v741, v743);
            x704 = v744;
            const tb_lanes v745 = x705;
            const tb_lanes v746 = tb_lanes_select(v728, v742, v745);
            x705 = v746;
            x706 = tb_lanes_or(x706, v728);
        }
        const tb_lanes v747 = x704;
        const tb_lanes v748 = x705;
        x763 = tb_lanes_bits(0u);
        const tb_lanes v771 = tb_lanes_le_f(in[17], tb_lanes_bits(0x0u));
        const tb_lanes v772 = x761;
        const tb_lanes v773 = tb_lanes_select(v771, tb_lanes_bits(0x40000000u), v772);
        x761 = v773;
        const tb_lanes v774 = x762;
        const tb_lanes v775 = tb_lanes_select(v771, tb_lanes_bits(0x40000000u), v774);
        x762 = v775;
        x763 = tb_lanes_or(x763, v771);
        const tb_lanes v777 = tb_lanes_not(x763);
        if (tb_lanes_any(v777))
        {
            const tb_lanes v778 = tb_lanes_div_f(in[15], in[17]);
            const tb_lanes v779 = tb_lanes_div_f(in[16], in[17]);
            const tb_lanes v780 = tb_lanes_div_f(in[12], in[14]);
            const tb_lanes v781 = tb_lanes_div_f(in[13], in[14]);
            const tb_lanes v782 = tb_lanes_sub_f(v778, v780);
            const tb_lanes v783 = tb_lanes_sub_f(v779, v781);
            const tb_lanes v784 = x759;
            const tb_lanes v785 = tb_lanes_select(v777, v782, v784);
            x759 = v785;
            const tb_lanes v786 = x760;
            const tb_lanes v787 = tb_lanes_select(v777, v783, v786);
            x760 = v787;
            const tb_lanes v788 = tb_lanes_mul_f(v785, tb_lanes_bits(0x3f000000u));
            const tb_lanes v789 = tb_lanes_mul_f(v787, tb_lanes_bits(0xbf000000u));
            const tb_lanes v791 = tb_lanes_max_f(v788, tb_lanes_bits(0xc0000000u));
            const tb_lanes v792 = tb_lanes_min_f(v791, tb_lanes_bits(0x40000000u));
            const tb_lanes v794 = tb_lanes_max_f(v789, tb_lanes_bits(0xc0000000u));
            const tb_lanes v795 = tb_lanes_min_f(v794, tb_lanes_bits(0x40000000u));
            const tb_lanes v796 = x761;
            const tb_lanes v797 = tb_lanes_select(v777, v792, v796);
            x761 = v797;
            const tb_lanes v798 = x762;
            const tb_lanes v799 = tb_lanes_select(v777, v795, v798);
            x762 = v799;
            x763 = tb_lanes_or(x763, v777);
        }
        const tb_lanes v800 = x761;
        const tb_lanes v801 = x762;
        out[0] = v458;
        out[1] = v463;
        out[2] = v468;
        out[3] = v696;
        out[4] = v747;
        out[5] = v748;
        out[6] = v637;
        out[7] = v647;
        out[8] = v668;
        out[9] = v752;
        out[10] = v682;
        out[11] = v683;
        out[12] = v684;
        out[13] = tb_lanes_bits(0x3f800000u);
        out[14] = v800;
        out[15] = v801;
        out[16] = x0;
        in += 21;
        out += 17;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 8, tb_soft_outputs, 5,
    tb_soft_slots, 7, 21, 16, true, true};
/* coverage-on */
