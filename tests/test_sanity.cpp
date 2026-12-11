#include <gtest/gtest.h>
#include "engine/version.hpp"

TEST(Sanity, VersionIsSet) {
    EXPECT_EQ(engine::version(), "0.1.0");
}