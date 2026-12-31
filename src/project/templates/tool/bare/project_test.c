/* A file named _test.c holds tests: it is found, and never ships. Tests are best beside
 * what they test. */
#include "badger/semver.h"
#include "badger/test.h"
#include "badger_project.h"

TB_TEST(project, has_a_version)
{
    TB_TEST_EXPECT(tb_semver_is_valid(PROJECT_VERSION));
}
