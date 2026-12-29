/* clang-format off */
/* MainPS of /Engine/Private/Material.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Material_MainPS
#define TB_SOFT_HASH UINT64_C(0x8a3eb694060989bb)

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
    const tb_lanes v300 = tb_soft_constant(context, 1, 220);
    const tb_lanes v314 = tb_soft_constant(context, 1, 152);
    const tb_lanes v320 = tb_soft_constant(context, 1, 232);
    const tb_lanes v322 = tb_lanes_and(v320, tb_lanes_bits(0x4u));
    const tb_lanes v323 = tb_lanes_ne_i(v322, tb_lanes_bits(0x0u));
    const tb_lanes v332 = tb_soft_constant(context, 1, 220);
    const tb_lanes v347 = tb_soft_constant(context, 1, 332);
    const tb_lanes v365 = tb_soft_constant(context, 1, 232);
    const tb_lanes v367 = tb_lanes_and(v365, tb_lanes_bits(0x1u));
    const tb_lanes v368 = tb_lanes_ne_i(v367, tb_lanes_bits(0x0u));
    const tb_lanes v376 = tb_soft_constant(context, 1, 232);
    const tb_lanes v378 = tb_lanes_and(v376, tb_lanes_bits(0x2u));
    const tb_lanes v379 = tb_lanes_ne_i(v378, tb_lanes_bits(0x0u));
    const tb_lanes v383 = tb_lanes_and(v379, tb_lanes_bits(0x1u));
    const tb_lanes v397 = tb_soft_constant(context, 1, 220);
    const tb_lanes v578 = tb_soft_constant(context, 1, 148);
    const tb_lanes v587 = tb_soft_constant(context, 1, 144);
    const tb_lanes v597 = tb_soft_constant(context, 1, 208);
    const tb_lanes v604 = tb_soft_constant(context, 1, 220);
    const tb_lanes v621 = tb_soft_constant(context, 1, 220);
    const tb_lanes v627 = tb_soft_constant(context, 1, 192);
    const tb_lanes v628 = tb_soft_constant(context, 1, 196);
    const tb_lanes v629 = tb_soft_constant(context, 1, 200);
    const tb_lanes v641 = tb_soft_constant(context, 1, 232);
    const tb_lanes v643 = tb_lanes_and(v641, tb_lanes_bits(0x10u));
    const tb_lanes v644 = tb_lanes_ne_i(v643, tb_lanes_bits(0x0u));
    const tb_lanes v645 = tb_lanes_select(v644, tb_lanes_bits(0x0u), tb_lanes_bits(0x3f800000u));
    const tb_lanes v701 = tb_soft_constant(context, 1, 156);
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x218 = tb_lanes_bits(0u);
        tb_lanes x219 = tb_lanes_bits(0u);
        tb_lanes x220 = tb_lanes_bits(0u);
        tb_lanes x225 = tb_lanes_bits(0u);
        tb_lanes x226 = tb_lanes_bits(0u);
        tb_lanes x227 = tb_lanes_bits(0u);
        tb_lanes x228 = tb_lanes_bits(0u);
        tb_lanes x651 = tb_lanes_bits(0u);
        tb_lanes x652 = tb_lanes_bits(0u);
        tb_lanes x653 = tb_lanes_bits(0u);
        tb_lanes x654 = tb_lanes_bits(0u);
        tb_lanes x655 = tb_lanes_bits(0u);
        tb_lanes x708 = tb_lanes_bits(0u);
        tb_lanes x709 = tb_lanes_bits(0u);
        tb_lanes x710 = tb_lanes_bits(0u);
        tb_lanes x711 = tb_lanes_bits(0u);
        tb_lanes x712 = tb_lanes_bits(0u);
        const tb_lanes4 v99 = tb_soft_sample(&context->slots[0], &context->slots[1], in[10], in[11], v98);
        const tb_lanes v108 = tb_lanes_mul_f(v99.part[0], v104);
        const tb_lanes v109 = tb_lanes_mul_f(v99.part[1], v105);
        const tb_lanes v110 = tb_lanes_mul_f(v99.part[2], v106);
        const tb_lanes4 v301 = tb_soft_sample(&context->slots[2], &context->slots[1], in[10], in[11], v300);
        const tb_lanes v306 = tb_lanes_mul_f(v301.part[0], tb_lanes_bits(0x40000000u));
        const tb_lanes v307 = tb_lanes_mul_f(v301.part[1], tb_lanes_bits(0x40000000u));
        const tb_lanes v308 = tb_lanes_mul_f(v301.part[2], tb_lanes_bits(0x40000000u));
        const tb_lanes v309 = tb_lanes_sub_f(v306, tb_lanes_bits(0x3f800000u));
        const tb_lanes v310 = tb_lanes_sub_f(v307, tb_lanes_bits(0x3f800000u));
        const tb_lanes v311 = tb_lanes_sub_f(v308, tb_lanes_bits(0x3f800000u));
        x218 = v309;
        x219 = v310;
        x220 = v311;
        const tb_lanes v316 = tb_lanes_mul_f(v309, v314);
        const tb_lanes v317 = tb_lanes_mul_f(v310, v314);
        x218 = v316;
        x219 = v317;
        if (tb_lanes_any(v323))
        {
            const tb_lanes4 v333 = tb_soft_sample(&context->slots[6], &context->slots[1], in[18], in[19], v332);
            const tb_lanes v338 = tb_lanes_mul_f(v333.part[0], tb_lanes_bits(0x40000000u));
            const tb_lanes v339 = tb_lanes_mul_f(v333.part[1], tb_lanes_bits(0x40000000u));
            const tb_lanes v340 = tb_lanes_mul_f(v333.part[2], tb_lanes_bits(0x40000000u));
            const tb_lanes v341 = tb_lanes_sub_f(v338, tb_lanes_bits(0x3f800000u));
            const tb_lanes v342 = tb_lanes_sub_f(v339, tb_lanes_bits(0x3f800000u));
            const tb_lanes v343 = tb_lanes_sub_f(v340, tb_lanes_bits(0x3f800000u));
            const tb_lanes v348 = tb_lanes_mul_f(v341, v347);
            const tb_lanes v349 = tb_lanes_mul_f(v342, v347);
            const tb_lanes v350 = tb_lanes_add_f(v316, v348);
            const tb_lanes v351 = tb_lanes_add_f(v317, v349);
            const tb_lanes v352 = tb_lanes_mul_f(v311, v343);
            x218 = v350;
            x219 = v351;
            x220 = v352;
        }
        const tb_lanes v354 = tb_lanes_mul_f(in[7], in[7]);
        const tb_lanes v355 = tb_lanes_mul_f(in[8], in[8]);
        const tb_lanes v356 = tb_lanes_add_f(v354, v355);
        const tb_lanes v357 = tb_lanes_mul_f(in[9], in[9]);
        const tb_lanes v358 = tb_lanes_add_f(v356, v357);
        const tb_lanes v359 = tb_lanes_rsqrt_f(v358);
        const tb_lanes v360 = tb_lanes_mul_f(in[7], v359);
        const tb_lanes v361 = tb_lanes_mul_f(in[8], v359);
        const tb_lanes v362 = tb_lanes_mul_f(in[9], v359);
        x225 = v360;
        x226 = v361;
        x227 = v362;
        x228 = v368;
        if (tb_lanes_any(v368))
        {
            const tb_lanes v381 = tb_lanes_and(in[20], tb_lanes_bits(0x1u));
            const tb_lanes v384 = tb_lanes_eq_i(v381, v383);
            x228 = v384;
        }
        const tb_lanes v386 = x228;
        const tb_lanes v387 = tb_lanes_neg_f(v360);
        const tb_lanes v388 = tb_lanes_neg_f(v361);
        const tb_lanes v389 = tb_lanes_neg_f(v362);
        const tb_lanes v390 = tb_lanes_select(v386, v387, v360);
        x225 = v390;
        const tb_lanes v391 = tb_lanes_select(v386, v388, v361);
        x226 = v391;
        const tb_lanes v392 = tb_lanes_select(v386, v389, v362);
        x227 = v392;
        const tb_lanes4 v398 = tb_soft_sample(&context->slots[3], &context->slots[1], in[10], in[11], v397);
        const tb_lanes v406 = tb_lanes_max_f(v108, tb_lanes_bits(0x0u));
        const tb_lanes v407 = tb_lanes_min_f(v406, tb_lanes_bits(0x3f800000u));
        const tb_lanes v411 = tb_lanes_max_f(v109, tb_lanes_bits(0x0u));
        const tb_lanes v412 = tb_lanes_min_f(v411, tb_lanes_bits(0x3f800000u));
        const tb_lanes v416 = tb_lanes_max_f(v110, tb_lanes_bits(0x0u));
        const tb_lanes v417 = tb_lanes_min_f(v416, tb_lanes_bits(0x3f800000u));
        const tb_lanes v423 = x225;
        const tb_lanes v424 = x226;
        const tb_lanes v425 = x227;
        const tb_lanes v426 = x218;
        const tb_lanes v427 = x219;
        const tb_lanes v428 = x220;
        const tb_lanes v475 = tb_lanes_ddx_f(in[4]);
        const tb_lanes v476 = tb_lanes_ddx_f(in[5]);
        const tb_lanes v477 = tb_lanes_ddx_f(in[6]);
        const tb_lanes v478 = tb_lanes_ddy_f(in[4]);
        const tb_lanes v479 = tb_lanes_ddy_f(in[5]);
        const tb_lanes v480 = tb_lanes_ddy_f(in[6]);
        const tb_lanes v481 = tb_lanes_ddx_f(in[10]);
        const tb_lanes v482 = tb_lanes_ddx_f(in[11]);
        const tb_lanes v483 = tb_lanes_ddy_f(in[10]);
        const tb_lanes v484 = tb_lanes_ddy_f(in[11]);
        const tb_lanes v485 = tb_lanes_mul_f(v479, v425);
        const tb_lanes v486 = tb_lanes_mul_f(v480, v424);
        const tb_lanes v487 = tb_lanes_sub_f(v485, v486);
        const tb_lanes v488 = tb_lanes_mul_f(v480, v423);
        const tb_lanes v489 = tb_lanes_mul_f(v478, v425);
        const tb_lanes v490 = tb_lanes_sub_f(v488, v489);
        const tb_lanes v491 = tb_lanes_mul_f(v478, v424);
        const tb_lanes v492 = tb_lanes_mul_f(v479, v423);
        const tb_lanes v493 = tb_lanes_sub_f(v491, v492);
        const tb_lanes v494 = tb_lanes_mul_f(v424, v477);
        const tb_lanes v495 = tb_lanes_mul_f(v425, v476);
        const tb_lanes v496 = tb_lanes_sub_f(v494, v495);
        const tb_lanes v497 = tb_lanes_mul_f(v425, v475);
        const tb_lanes v498 = tb_lanes_mul_f(v423, v477);
        const tb_lanes v499 = tb_lanes_sub_f(v497, v498);
        const tb_lanes v500 = tb_lanes_mul_f(v423, v476);
        const tb_lanes v501 = tb_lanes_mul_f(v424, v475);
        const tb_lanes v502 = tb_lanes_sub_f(v500, v501);
        const tb_lanes v503 = tb_lanes_mul_f(v487, v481);
        const tb_lanes v504 = tb_lanes_mul_f(v490, v481);
        const tb_lanes v505 = tb_lanes_mul_f(v493, v481);
        const tb_lanes v506 = tb_lanes_mul_f(v496, v483);
        const tb_lanes v507 = tb_lanes_mul_f(v499, v483);
        const tb_lanes v508 = tb_lanes_mul_f(v502, v483);
        const tb_lanes v509 = tb_lanes_add_f(v503, v506);
        const tb_lanes v510 = tb_lanes_add_f(v504, v507);
        const tb_lanes v511 = tb_lanes_add_f(v505, v508);
        const tb_lanes v512 = tb_lanes_mul_f(v487, v482);
        const tb_lanes v513 = tb_lanes_mul_f(v490, v482);
        const tb_lanes v514 = tb_lanes_mul_f(v493, v482);
        const tb_lanes v515 = tb_lanes_mul_f(v496, v484);
        const tb_lanes v516 = tb_lanes_mul_f(v499, v484);
        const tb_lanes v517 = tb_lanes_mul_f(v502, v484);
        const tb_lanes v518 = tb_lanes_add_f(v512, v515);
        const tb_lanes v519 = tb_lanes_add_f(v513, v516);
        const tb_lanes v520 = tb_lanes_add_f(v514, v517);
        const tb_lanes v521 = tb_lanes_mul_f(v509, v509);
        const tb_lanes v522 = tb_lanes_mul_f(v510, v510);
        const tb_lanes v523 = tb_lanes_add_f(v521, v522);
        const tb_lanes v524 = tb_lanes_mul_f(v511, v511);
        const tb_lanes v525 = tb_lanes_add_f(v523, v524);
        const tb_lanes v526 = tb_lanes_mul_f(v518, v518);
        const tb_lanes v527 = tb_lanes_mul_f(v519, v519);
        const tb_lanes v528 = tb_lanes_add_f(v526, v527);
        const tb_lanes v529 = tb_lanes_mul_f(v520, v520);
        const tb_lanes v530 = tb_lanes_add_f(v528, v529);
        const tb_lanes v531 = tb_lanes_max_f(v525, v530);
        const tb_lanes v532 = tb_lanes_mul_f(v476, v480);
        const tb_lanes v533 = tb_lanes_mul_f(v477, v479);
        const tb_lanes v534 = tb_lanes_sub_f(v532, v533);
        const tb_lanes v535 = tb_lanes_mul_f(v477, v478);
        const tb_lanes v536 = tb_lanes_mul_f(v475, v480);
        const tb_lanes v537 = tb_lanes_sub_f(v535, v536);
        const tb_lanes v538 = tb_lanes_mul_f(v475, v479);
        const tb_lanes v539 = tb_lanes_mul_f(v476, v478);
        const tb_lanes v540 = tb_lanes_sub_f(v538, v539);
        const tb_lanes v541 = tb_lanes_mul_f(v534, v423);
        const tb_lanes v542 = tb_lanes_mul_f(v537, v424);
        const tb_lanes v543 = tb_lanes_add_f(v541, v542);
        const tb_lanes v544 = tb_lanes_mul_f(v540, v425);
        const tb_lanes v545 = tb_lanes_add_f(v543, v544);
        const tb_lanes v546 = tb_lanes_lt_f(v545, tb_lanes_bits(0x0u));
        const tb_lanes v547 = tb_lanes_select(v546, tb_lanes_bits(0xbf800000u), tb_lanes_bits(0x3f800000u));
        const tb_lanes v548 = tb_lanes_max_f(v531, tb_lanes_bits(0x1e3ce508u));
        const tb_lanes v549 = tb_lanes_rsqrt_f(v548);
        const tb_lanes v550 = tb_lanes_mul_f(v549, v547);
        const tb_lanes v551 = tb_lanes_mul_f(v426, v550);
        const tb_lanes v552 = tb_lanes_mul_f(v509, v551);
        const tb_lanes v553 = tb_lanes_mul_f(v510, v551);
        const tb_lanes v554 = tb_lanes_mul_f(v511, v551);
        const tb_lanes v555 = tb_lanes_mul_f(v427, v550);
        const tb_lanes v556 = tb_lanes_mul_f(v518, v555);
        const tb_lanes v557 = tb_lanes_mul_f(v519, v555);
        const tb_lanes v558 = tb_lanes_mul_f(v520, v555);
        const tb_lanes v559 = tb_lanes_sub_f(v552, v556);
        const tb_lanes v560 = tb_lanes_sub_f(v553, v557);
        const tb_lanes v561 = tb_lanes_sub_f(v554, v558);
        const tb_lanes v562 = tb_lanes_mul_f(v423, v428);
        const tb_lanes v563 = tb_lanes_mul_f(v424, v428);
        const tb_lanes v564 = tb_lanes_mul_f(v425, v428);
        const tb_lanes v565 = tb_lanes_add_f(v559, v562);
        const tb_lanes v566 = tb_lanes_add_f(v560, v563);
        const tb_lanes v567 = tb_lanes_add_f(v561, v564);
        const tb_lanes v568 = tb_lanes_mul_f(v565, v565);
        const tb_lanes v569 = tb_lanes_mul_f(v566, v566);
        const tb_lanes v570 = tb_lanes_add_f(v568, v569);
        const tb_lanes v571 = tb_lanes_mul_f(v567, v567);
        const tb_lanes v572 = tb_lanes_add_f(v570, v571);
        const tb_lanes v573 = tb_lanes_rsqrt_f(v572);
        const tb_lanes v574 = tb_lanes_mul_f(v565, v573);
        const tb_lanes v575 = tb_lanes_mul_f(v566, v573);
        const tb_lanes v576 = tb_lanes_mul_f(v567, v573);
        const tb_lanes v581 = tb_lanes_mul_f(v398.part[2], v578);
        const tb_lanes v585 = tb_lanes_max_f(v581, tb_lanes_bits(0x0u));
        const tb_lanes v586 = tb_lanes_min_f(v585, tb_lanes_bits(0x3f800000u));
        const tb_lanes v591 = tb_lanes_mul_f(v398.part[1], v587);
        const tb_lanes v595 = tb_lanes_max_f(v591, tb_lanes_bits(0x0u));
        const tb_lanes v596 = tb_lanes_min_f(v595, tb_lanes_bits(0x3f800000u));
        const tb_lanes4 v605 = tb_soft_sample(&context->slots[4], &context->slots[1], in[10], in[11], v604);
        const tb_lanes v610 = tb_lanes_sub_f(v605.part[0], tb_lanes_bits(0x3f800000u));
        const tb_lanes v611 = tb_lanes_mul_f(v597, v610);
        const tb_lanes v612 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v611);
        const tb_lanes v616 = tb_lanes_max_f(v612, tb_lanes_bits(0x0u));
        const tb_lanes v617 = tb_lanes_min_f(v616, tb_lanes_bits(0x3f800000u));
        const tb_lanes4 v622 = tb_soft_sample(&context->slots[5], &context->slots[1], in[10], in[11], v621);
        const tb_lanes v631 = tb_lanes_mul_f(v622.part[0], v627);
        const tb_lanes v632 = tb_lanes_mul_f(v622.part[1], v628);
        const tb_lanes v633 = tb_lanes_mul_f(v622.part[2], v629);
        x655 = tb_lanes_bits(0u);
        const tb_lanes v664 = tb_lanes_abs_f(v574);
        const tb_lanes v665 = tb_lanes_abs_f(v575);
        const tb_lanes v666 = tb_lanes_add_f(v664, v665);
        const tb_lanes v667 = tb_lanes_abs_f(v576);
        const tb_lanes v668 = tb_lanes_add_f(v666, v667);
        const tb_lanes v669 = tb_lanes_div_f(v574, v668);
        const tb_lanes v670 = tb_lanes_div_f(v575, v668);
        const tb_lanes v671 = tb_lanes_le_f(tb_lanes_bits(0x0u), v576);
        const tb_lanes v672 = x653;
        const tb_lanes v673 = tb_lanes_select(v671, v669, v672);
        x653 = v673;
        const tb_lanes v674 = x654;
        const tb_lanes v675 = tb_lanes_select(v671, v670, v674);
        x654 = v675;
        x655 = tb_lanes_or(x655, v671);
        const tb_lanes v677 = tb_lanes_not(x655);
        if (tb_lanes_any(v677))
        {
            const tb_lanes v678 = tb_lanes_le_f(tb_lanes_bits(0x0u), v669);
            const tb_lanes v679 = tb_lanes_select(v678, tb_lanes_bits(0x3f800000u), tb_lanes_bits(0xbf800000u));
            const tb_lanes v680 = tb_lanes_le_f(tb_lanes_bits(0x0u), v670);
            const tb_lanes v681 = tb_lanes_select(v680, tb_lanes_bits(0x3f800000u), tb_lanes_bits(0xbf800000u));
            const tb_lanes v682 = x651;
            const tb_lanes v683 = tb_lanes_select(v677, v679, v682);
            x651 = v683;
            const tb_lanes v684 = x652;
            const tb_lanes v685 = tb_lanes_select(v677, v681, v684);
            x652 = v685;
            const tb_lanes v686 = tb_lanes_abs_f(v670);
            const tb_lanes v687 = tb_lanes_abs_f(v669);
            const tb_lanes v688 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v686);
            const tb_lanes v689 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v687);
            const tb_lanes v690 = tb_lanes_mul_f(v688, v683);
            const tb_lanes v691 = tb_lanes_mul_f(v689, v685);
            const tb_lanes v692 = x653;
            const tb_lanes v693 = tb_lanes_select(v677, v690, v692);
            x653 = v693;
            const tb_lanes v694 = x654;
            const tb_lanes v695 = tb_lanes_select(v677, v691, v694);
            x654 = v695;
            x655 = tb_lanes_or(x655, v677);
        }
        const tb_lanes v696 = x653;
        const tb_lanes v697 = x654;
        x712 = tb_lanes_bits(0u);
        const tb_lanes v720 = tb_lanes_le_f(in[17], tb_lanes_bits(0x0u));
        const tb_lanes v721 = x710;
        const tb_lanes v722 = tb_lanes_select(v720, tb_lanes_bits(0x40000000u), v721);
        x710 = v722;
        const tb_lanes v723 = x711;
        const tb_lanes v724 = tb_lanes_select(v720, tb_lanes_bits(0x40000000u), v723);
        x711 = v724;
        x712 = tb_lanes_or(x712, v720);
        const tb_lanes v726 = tb_lanes_not(x712);
        if (tb_lanes_any(v726))
        {
            const tb_lanes v727 = tb_lanes_div_f(in[15], in[17]);
            const tb_lanes v728 = tb_lanes_div_f(in[16], in[17]);
            const tb_lanes v729 = tb_lanes_div_f(in[12], in[14]);
            const tb_lanes v730 = tb_lanes_div_f(in[13], in[14]);
            const tb_lanes v731 = tb_lanes_sub_f(v727, v729);
            const tb_lanes v732 = tb_lanes_sub_f(v728, v730);
            const tb_lanes v733 = x708;
            const tb_lanes v734 = tb_lanes_select(v726, v731, v733);
            x708 = v734;
            const tb_lanes v735 = x709;
            const tb_lanes v736 = tb_lanes_select(v726, v732, v735);
            x709 = v736;
            const tb_lanes v737 = tb_lanes_mul_f(v734, tb_lanes_bits(0x3f000000u));
            const tb_lanes v738 = tb_lanes_mul_f(v736, tb_lanes_bits(0xbf000000u));
            const tb_lanes v740 = tb_lanes_max_f(v737, tb_lanes_bits(0xc0000000u));
            const tb_lanes v741 = tb_lanes_min_f(v740, tb_lanes_bits(0x40000000u));
            const tb_lanes v743 = tb_lanes_max_f(v738, tb_lanes_bits(0xc0000000u));
            const tb_lanes v744 = tb_lanes_min_f(v743, tb_lanes_bits(0x40000000u));
            const tb_lanes v745 = x710;
            const tb_lanes v746 = tb_lanes_select(v726, v741, v745);
            x710 = v746;
            const tb_lanes v747 = x711;
            const tb_lanes v748 = tb_lanes_select(v726, v744, v747);
            x711 = v748;
            x712 = tb_lanes_or(x712, v726);
        }
        const tb_lanes v749 = x710;
        const tb_lanes v750 = x711;
        out[0] = v407;
        out[1] = v412;
        out[2] = v417;
        out[3] = v645;
        out[4] = v696;
        out[5] = v697;
        out[6] = v586;
        out[7] = v596;
        out[8] = v617;
        out[9] = v701;
        out[10] = v631;
        out[11] = v632;
        out[12] = v633;
        out[13] = tb_lanes_bits(0x3f800000u);
        out[14] = v749;
        out[15] = v750;
        in += 21;
        out += 16;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 8, tb_soft_outputs, 5,
    tb_soft_slots, 7, 21, 16, true, false};
/* coverage-on */
