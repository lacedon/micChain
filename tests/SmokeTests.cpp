#include <catch2/catch_test_macros.hpp>

namespace micchain { int placeholder(); }

TEST_CASE("core links") { REQUIRE(micchain::placeholder() == 1); }
