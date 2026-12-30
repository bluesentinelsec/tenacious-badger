/* The courtyard's fair, which the renderer is measured with: a moment of it is
 * always the same, so that two measurements compare, and everything is where it
 * can be seen and lit. */
#include "badger/test.h"

#include "courtyard_fair.h"

#include <math.h>
#include <stddef.h>

/* The yard within its walls, and its walls' height. */
#define YARD_HALF 9.0f
#define YARD_BACK -8.0f
#define YARD_FRONT 8.0f
#define YARD_HEIGHT 5.0f

static bool in_yard(tb_vec3 place)
{
    return fabsf(place.x) < YARD_HALF && place.z > YARD_BACK && place.z < YARD_FRONT &&
           place.y >= 0.0f && place.y < YARD_HEIGHT;
}

TB_TEST(courtyard_fair, lanterns_and_visitors_stay_in_the_yard)
{
    for (int moment = 0; moment < 200; moment++)
    {
        const double seconds = (double)moment * 37.3;
        for (size_t lantern = 0; lantern < FAIR_LANTERNS; lantern++)
        {
            /* Over the visitors' heads. */
            TB_TEST_REQUIRE(in_yard(fair_lantern(lantern, seconds)));
            TB_TEST_REQUIRE(fair_lantern(lantern, seconds).y > 2.5f);
        }
        for (size_t visitor = 0; visitor < FAIR_VISITORS; visitor++)
        {
            TB_TEST_REQUIRE(in_yard(fair_visitor(visitor, seconds).position));
        }
    }
    for (size_t glass = 0; glass < FAIR_GLASS; glass++)
    {
        TB_TEST_REQUIRE(in_yard(fair_glass(glass).position));
    }
}

TB_TEST(courtyard_fair, a_moment_is_always_the_same)
{
    for (size_t visitor = 0; visitor < FAIR_VISITORS; visitor++)
    {
        const fair_place once = fair_visitor(visitor, 12.5);
        const fair_place again = fair_visitor(visitor, 12.5);
        TB_TEST_REQUIRE(tb_vec3_distance(once.position, again.position) == 0.0f);
        TB_TEST_REQUIRE(once.turn == again.turn);
    }
}

TB_TEST(courtyard_fair, visitors_walk_no_faster_than_their_feet)
{
    const double step = 1.0 / 60.0;

    for (size_t visitor = 0; visitor < FAIR_VISITORS; visitor++)
    {
        const tb_vec3 from = fair_visitor(visitor, 20.0).position;
        const tb_vec3 to = fair_visitor(visitor, 20.0 + step).position;
        TB_TEST_REQUIRE(tb_vec3_distance(from, to) < 1.3f * (float)step);
        TB_TEST_REQUIRE(tb_vec3_distance(from, to) > 0.0f);
    }
}

TB_TEST(courtyard_fair, hills_rise_behind_the_back_wall)
{
    for (size_t hill = 0; hill < FAIR_HILLS; hill++)
    {
        TB_TEST_REQUIRE(fair_hill(hill).position.z < YARD_BACK - 1.0f);
        if (hill >= FAIR_HILL_COLUMNS)
        {
            TB_TEST_REQUIRE(fair_hill(hill).position.y >
                            fair_hill(hill - FAIR_HILL_COLUMNS).position.y);
        }
    }
}
