/* clang-format off */
/* MainPS of /Engine/Private/Material.hlsl, written by badger-shaderc: do not edit (docs/shaders.md). */
/* coverage-off: which way a shader goes is its own tests' to cover */
#include "soft_shaders.h"

#define TB_SOFT_NAME tb_soft_shader_Material_MainPS
#define TB_SOFT_HASH UINT64_C(0xcc8110b8a3b10237)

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
    const tb_lanes v571 = tb_soft_constant(context, 1, 148);
    const tb_lanes v579 = tb_soft_constant(context, 1, 144);
    const tb_lanes v588 = tb_soft_constant(context, 1, 208);
    const tb_lanes v595 = tb_soft_constant(context, 1, 220);
    const tb_lanes v611 = tb_soft_constant(context, 1, 220);
    const tb_lanes v617 = tb_soft_constant(context, 1, 192);
    const tb_lanes v618 = tb_soft_constant(context, 1, 196);
    const tb_lanes v619 = tb_soft_constant(context, 1, 200);
    const tb_lanes v684 = tb_soft_constant(context, 1, 156);
    for (size_t at = 0; at < count; at++)
    {
        tb_lanes x215 = tb_lanes_bits(0u);
        tb_lanes x216 = tb_lanes_bits(0u);
        tb_lanes x217 = tb_lanes_bits(0u);
        tb_lanes x222 = tb_lanes_bits(0u);
        tb_lanes x223 = tb_lanes_bits(0u);
        tb_lanes x224 = tb_lanes_bits(0u);
        tb_lanes x225 = tb_lanes_bits(0u);
        tb_lanes x634 = tb_lanes_bits(0u);
        tb_lanes x635 = tb_lanes_bits(0u);
        tb_lanes x636 = tb_lanes_bits(0u);
        tb_lanes x637 = tb_lanes_bits(0u);
        tb_lanes x638 = tb_lanes_bits(0u);
        tb_lanes x691 = tb_lanes_bits(0u);
        tb_lanes x692 = tb_lanes_bits(0u);
        tb_lanes x693 = tb_lanes_bits(0u);
        tb_lanes x694 = tb_lanes_bits(0u);
        tb_lanes x695 = tb_lanes_bits(0u);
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
        const tb_lanes v402 = tb_lanes_max_f(v108, tb_lanes_bits(0x0u));
        const tb_lanes v403 = tb_lanes_min_f(v402, tb_lanes_bits(0x3f800000u));
        const tb_lanes v406 = tb_lanes_max_f(v109, tb_lanes_bits(0x0u));
        const tb_lanes v407 = tb_lanes_min_f(v406, tb_lanes_bits(0x3f800000u));
        const tb_lanes v410 = tb_lanes_max_f(v110, tb_lanes_bits(0x0u));
        const tb_lanes v411 = tb_lanes_min_f(v410, tb_lanes_bits(0x3f800000u));
        const tb_lanes v416 = x222;
        const tb_lanes v417 = x223;
        const tb_lanes v418 = x224;
        const tb_lanes v419 = x215;
        const tb_lanes v420 = x216;
        const tb_lanes v421 = x217;
        const tb_lanes v468 = tb_lanes_ddx_f(in[4]);
        const tb_lanes v469 = tb_lanes_ddx_f(in[5]);
        const tb_lanes v470 = tb_lanes_ddx_f(in[6]);
        const tb_lanes v471 = tb_lanes_ddy_f(in[4]);
        const tb_lanes v472 = tb_lanes_ddy_f(in[5]);
        const tb_lanes v473 = tb_lanes_ddy_f(in[6]);
        const tb_lanes v474 = tb_lanes_ddx_f(in[10]);
        const tb_lanes v475 = tb_lanes_ddx_f(in[11]);
        const tb_lanes v476 = tb_lanes_ddy_f(in[10]);
        const tb_lanes v477 = tb_lanes_ddy_f(in[11]);
        const tb_lanes v478 = tb_lanes_mul_f(v473, v417);
        const tb_lanes v479 = tb_lanes_mul_f(v472, v418);
        const tb_lanes v480 = tb_lanes_sub_f(v479, v478);
        const tb_lanes v481 = tb_lanes_mul_f(v471, v418);
        const tb_lanes v482 = tb_lanes_mul_f(v473, v416);
        const tb_lanes v483 = tb_lanes_sub_f(v482, v481);
        const tb_lanes v484 = tb_lanes_mul_f(v472, v416);
        const tb_lanes v485 = tb_lanes_mul_f(v471, v417);
        const tb_lanes v486 = tb_lanes_sub_f(v485, v484);
        const tb_lanes v487 = tb_lanes_mul_f(v418, v469);
        const tb_lanes v488 = tb_lanes_mul_f(v417, v470);
        const tb_lanes v489 = tb_lanes_sub_f(v488, v487);
        const tb_lanes v490 = tb_lanes_mul_f(v416, v470);
        const tb_lanes v491 = tb_lanes_mul_f(v418, v468);
        const tb_lanes v492 = tb_lanes_sub_f(v491, v490);
        const tb_lanes v493 = tb_lanes_mul_f(v417, v468);
        const tb_lanes v494 = tb_lanes_mul_f(v416, v469);
        const tb_lanes v495 = tb_lanes_sub_f(v494, v493);
        const tb_lanes v496 = tb_lanes_mul_f(v480, v474);
        const tb_lanes v497 = tb_lanes_mul_f(v483, v474);
        const tb_lanes v498 = tb_lanes_mul_f(v486, v474);
        const tb_lanes v499 = tb_lanes_mul_f(v489, v476);
        const tb_lanes v500 = tb_lanes_mul_f(v492, v476);
        const tb_lanes v501 = tb_lanes_mul_f(v495, v476);
        const tb_lanes v502 = tb_lanes_add_f(v496, v499);
        const tb_lanes v503 = tb_lanes_add_f(v497, v500);
        const tb_lanes v504 = tb_lanes_add_f(v498, v501);
        const tb_lanes v505 = tb_lanes_mul_f(v480, v475);
        const tb_lanes v506 = tb_lanes_mul_f(v483, v475);
        const tb_lanes v507 = tb_lanes_mul_f(v486, v475);
        const tb_lanes v508 = tb_lanes_mul_f(v489, v477);
        const tb_lanes v509 = tb_lanes_mul_f(v492, v477);
        const tb_lanes v510 = tb_lanes_mul_f(v495, v477);
        const tb_lanes v511 = tb_lanes_add_f(v505, v508);
        const tb_lanes v512 = tb_lanes_add_f(v506, v509);
        const tb_lanes v513 = tb_lanes_add_f(v507, v510);
        const tb_lanes v514 = tb_lanes_mul_f(v502, v502);
        const tb_lanes v515 = tb_lanes_mul_f(v503, v503);
        const tb_lanes v516 = tb_lanes_add_f(v514, v515);
        const tb_lanes v517 = tb_lanes_mul_f(v504, v504);
        const tb_lanes v518 = tb_lanes_add_f(v516, v517);
        const tb_lanes v519 = tb_lanes_mul_f(v511, v511);
        const tb_lanes v520 = tb_lanes_mul_f(v512, v512);
        const tb_lanes v521 = tb_lanes_add_f(v519, v520);
        const tb_lanes v522 = tb_lanes_mul_f(v513, v513);
        const tb_lanes v523 = tb_lanes_add_f(v521, v522);
        const tb_lanes v524 = tb_lanes_max_f(v518, v523);
        const tb_lanes v525 = tb_lanes_mul_f(v470, v472);
        const tb_lanes v526 = tb_lanes_mul_f(v469, v473);
        const tb_lanes v527 = tb_lanes_sub_f(v526, v525);
        const tb_lanes v528 = tb_lanes_mul_f(v468, v473);
        const tb_lanes v529 = tb_lanes_mul_f(v470, v471);
        const tb_lanes v530 = tb_lanes_sub_f(v529, v528);
        const tb_lanes v531 = tb_lanes_mul_f(v469, v471);
        const tb_lanes v532 = tb_lanes_mul_f(v468, v472);
        const tb_lanes v533 = tb_lanes_sub_f(v532, v531);
        const tb_lanes v534 = tb_lanes_mul_f(v527, v416);
        const tb_lanes v535 = tb_lanes_mul_f(v530, v417);
        const tb_lanes v536 = tb_lanes_add_f(v534, v535);
        const tb_lanes v537 = tb_lanes_mul_f(v533, v418);
        const tb_lanes v538 = tb_lanes_add_f(v536, v537);
        const tb_lanes v539 = tb_lanes_lt_f(v538, tb_lanes_bits(0x0u));
        const tb_lanes v540 = tb_lanes_select(v539, tb_lanes_bits(0xbf800000u), tb_lanes_bits(0x3f800000u));
        const tb_lanes v541 = tb_lanes_max_f(v524, tb_lanes_bits(0x1e3ce508u));
        const tb_lanes v542 = tb_lanes_rsqrt_f(v541);
        const tb_lanes v543 = tb_lanes_mul_f(v542, v540);
        const tb_lanes v544 = tb_lanes_mul_f(v419, v543);
        const tb_lanes v545 = tb_lanes_mul_f(v502, v544);
        const tb_lanes v546 = tb_lanes_mul_f(v503, v544);
        const tb_lanes v547 = tb_lanes_mul_f(v504, v544);
        const tb_lanes v548 = tb_lanes_mul_f(v420, v543);
        const tb_lanes v549 = tb_lanes_mul_f(v511, v548);
        const tb_lanes v550 = tb_lanes_mul_f(v512, v548);
        const tb_lanes v551 = tb_lanes_mul_f(v513, v548);
        const tb_lanes v552 = tb_lanes_sub_f(v545, v549);
        const tb_lanes v553 = tb_lanes_sub_f(v546, v550);
        const tb_lanes v554 = tb_lanes_sub_f(v547, v551);
        const tb_lanes v555 = tb_lanes_mul_f(v416, v421);
        const tb_lanes v556 = tb_lanes_mul_f(v417, v421);
        const tb_lanes v557 = tb_lanes_mul_f(v418, v421);
        const tb_lanes v558 = tb_lanes_add_f(v552, v555);
        const tb_lanes v559 = tb_lanes_add_f(v553, v556);
        const tb_lanes v560 = tb_lanes_add_f(v554, v557);
        const tb_lanes v561 = tb_lanes_mul_f(v558, v558);
        const tb_lanes v562 = tb_lanes_mul_f(v559, v559);
        const tb_lanes v563 = tb_lanes_add_f(v561, v562);
        const tb_lanes v564 = tb_lanes_mul_f(v560, v560);
        const tb_lanes v565 = tb_lanes_add_f(v563, v564);
        const tb_lanes v566 = tb_lanes_rsqrt_f(v565);
        const tb_lanes v567 = tb_lanes_mul_f(v558, v566);
        const tb_lanes v568 = tb_lanes_mul_f(v559, v566);
        const tb_lanes v569 = tb_lanes_mul_f(v560, v566);
        const tb_lanes v574 = tb_lanes_mul_f(v395.part[2], v571);
        const tb_lanes v577 = tb_lanes_max_f(v574, tb_lanes_bits(0x0u));
        const tb_lanes v578 = tb_lanes_min_f(v577, tb_lanes_bits(0x3f800000u));
        const tb_lanes v583 = tb_lanes_mul_f(v395.part[1], v579);
        const tb_lanes v586 = tb_lanes_max_f(v583, tb_lanes_bits(0x0u));
        const tb_lanes v587 = tb_lanes_min_f(v586, tb_lanes_bits(0x3f800000u));
        const tb_lanes4 v596 = tb_soft_sample(&context->slots[4], &context->slots[1], in[10], in[11], v595);
        const tb_lanes v601 = tb_lanes_sub_f(v596.part[0], tb_lanes_bits(0x3f800000u));
        const tb_lanes v602 = tb_lanes_mul_f(v588, v601);
        const tb_lanes v603 = tb_lanes_add_f(tb_lanes_bits(0x3f800000u), v602);
        const tb_lanes v606 = tb_lanes_max_f(v603, tb_lanes_bits(0x0u));
        const tb_lanes v607 = tb_lanes_min_f(v606, tb_lanes_bits(0x3f800000u));
        const tb_lanes4 v612 = tb_soft_sample(&context->slots[5], &context->slots[1], in[10], in[11], v611);
        const tb_lanes v621 = tb_lanes_mul_f(v612.part[0], v617);
        const tb_lanes v622 = tb_lanes_mul_f(v612.part[1], v618);
        const tb_lanes v623 = tb_lanes_mul_f(v612.part[2], v619);
        x638 = tb_lanes_bits(0u);
        const tb_lanes v647 = tb_lanes_abs_f(v567);
        const tb_lanes v648 = tb_lanes_abs_f(v568);
        const tb_lanes v649 = tb_lanes_add_f(v647, v648);
        const tb_lanes v650 = tb_lanes_abs_f(v569);
        const tb_lanes v651 = tb_lanes_add_f(v649, v650);
        const tb_lanes v652 = tb_lanes_div_f(v567, v651);
        const tb_lanes v653 = tb_lanes_div_f(v568, v651);
        const tb_lanes v654 = tb_lanes_le_f(tb_lanes_bits(0x0u), v569);
        const tb_lanes v655 = x636;
        const tb_lanes v656 = tb_lanes_select(v654, v652, v655);
        x636 = v656;
        const tb_lanes v657 = x637;
        const tb_lanes v658 = tb_lanes_select(v654, v653, v657);
        x637 = v658;
        x638 = tb_lanes_or(x638, v654);
        const tb_lanes v660 = tb_lanes_not(x638);
        if (tb_lanes_any(v660))
        {
            const tb_lanes v661 = tb_lanes_le_f(tb_lanes_bits(0x0u), v652);
            const tb_lanes v662 = tb_lanes_select(v661, tb_lanes_bits(0x3f800000u), tb_lanes_bits(0xbf800000u));
            const tb_lanes v663 = tb_lanes_le_f(tb_lanes_bits(0x0u), v653);
            const tb_lanes v664 = tb_lanes_select(v663, tb_lanes_bits(0x3f800000u), tb_lanes_bits(0xbf800000u));
            const tb_lanes v665 = x634;
            const tb_lanes v666 = tb_lanes_select(v660, v662, v665);
            x634 = v666;
            const tb_lanes v667 = x635;
            const tb_lanes v668 = tb_lanes_select(v660, v664, v667);
            x635 = v668;
            const tb_lanes v669 = tb_lanes_abs_f(v653);
            const tb_lanes v670 = tb_lanes_abs_f(v652);
            const tb_lanes v671 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v669);
            const tb_lanes v672 = tb_lanes_sub_f(tb_lanes_bits(0x3f800000u), v670);
            const tb_lanes v673 = tb_lanes_mul_f(v671, v666);
            const tb_lanes v674 = tb_lanes_mul_f(v672, v668);
            const tb_lanes v675 = x636;
            const tb_lanes v676 = tb_lanes_select(v660, v673, v675);
            x636 = v676;
            const tb_lanes v677 = x637;
            const tb_lanes v678 = tb_lanes_select(v660, v674, v677);
            x637 = v678;
            x638 = tb_lanes_or(x638, v660);
        }
        const tb_lanes v679 = x636;
        const tb_lanes v680 = x637;
        x695 = tb_lanes_bits(0u);
        const tb_lanes v703 = tb_lanes_le_f(in[17], tb_lanes_bits(0x0u));
        const tb_lanes v704 = x693;
        const tb_lanes v705 = tb_lanes_select(v703, tb_lanes_bits(0x40000000u), v704);
        x693 = v705;
        const tb_lanes v706 = x694;
        const tb_lanes v707 = tb_lanes_select(v703, tb_lanes_bits(0x40000000u), v706);
        x694 = v707;
        x695 = tb_lanes_or(x695, v703);
        const tb_lanes v709 = tb_lanes_not(x695);
        if (tb_lanes_any(v709))
        {
            const tb_lanes v710 = tb_lanes_div_f(in[15], in[17]);
            const tb_lanes v711 = tb_lanes_div_f(in[16], in[17]);
            const tb_lanes v712 = tb_lanes_div_f(in[12], in[14]);
            const tb_lanes v713 = tb_lanes_div_f(in[13], in[14]);
            const tb_lanes v714 = tb_lanes_sub_f(v710, v712);
            const tb_lanes v715 = tb_lanes_sub_f(v711, v713);
            const tb_lanes v716 = x691;
            const tb_lanes v717 = tb_lanes_select(v709, v714, v716);
            x691 = v717;
            const tb_lanes v718 = x692;
            const tb_lanes v719 = tb_lanes_select(v709, v715, v718);
            x692 = v719;
            const tb_lanes v720 = tb_lanes_mul_f(v717, tb_lanes_bits(0x3f000000u));
            const tb_lanes v721 = tb_lanes_mul_f(v719, tb_lanes_bits(0xbf000000u));
            const tb_lanes v722 = tb_lanes_max_f(v720, tb_lanes_bits(0xc0000000u));
            const tb_lanes v723 = tb_lanes_min_f(v722, tb_lanes_bits(0x40000000u));
            const tb_lanes v724 = tb_lanes_max_f(v721, tb_lanes_bits(0xc0000000u));
            const tb_lanes v725 = tb_lanes_min_f(v724, tb_lanes_bits(0x40000000u));
            const tb_lanes v726 = x693;
            const tb_lanes v727 = tb_lanes_select(v709, v723, v726);
            x693 = v727;
            const tb_lanes v728 = x694;
            const tb_lanes v729 = tb_lanes_select(v709, v725, v728);
            x694 = v729;
            x695 = tb_lanes_or(x695, v709);
        }
        const tb_lanes v730 = x693;
        const tb_lanes v731 = x694;
        out[0] = v403;
        out[1] = v407;
        out[2] = v411;
        out[3] = tb_lanes_bits(0x3f800000u);
        out[4] = v679;
        out[5] = v680;
        out[6] = v578;
        out[7] = v587;
        out[8] = v607;
        out[9] = v684;
        out[10] = v621;
        out[11] = v622;
        out[12] = v623;
        out[13] = tb_lanes_bits(0x3f800000u);
        out[14] = v730;
        out[15] = v731;
        in += 21;
        out += 16;
    }
}
const tb_soft_shader TB_SOFT_NAME = {
    TB_SOFT_HASH, tb_soft_run, tb_soft_inputs, 8, tb_soft_outputs, 5,
    tb_soft_slots, 7, 21, 16, true, false};
/* coverage-on */
