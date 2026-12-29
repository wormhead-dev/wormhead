// SPDX-License-Identifier: GPL-3.0-or-later
#include <release_version.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

using wh::update::newer_release;
using wh::update::release_version;
using wh::update::ReleaseVersion;

TEST_CASE("a release tag reads as three numbers, with or without a leading v", "[update]") {
    CHECK(release_version("0.2.1") == ReleaseVersion{.major = "0", .minor = "2", .patch = "1"});
    CHECK(release_version("v1.10.0") == ReleaseVersion{.major = "1", .minor = "10", .patch = "0"});
    CHECK(release_version("0.0.0") == ReleaseVersion{.major = "0", .minor = "0", .patch = "0"});
    CHECK(release_version("123456789012345678901234567890.1.2") ==
          ReleaseVersion{.major = "123456789012345678901234567890", .minor = "1", .patch = "2"});

    const char* tag = GENERATE("", "v", "V2.0.3", "0.2", "0.2.1.0", "0.2.x", "v0.2.1-rc1", "0.2.*", "-1.2.3", "1..2",
                               "1.2.", "00.2.1", "0.02.1", "0.2.01", "1.02.3", "01.2.3");
    CAPTURE(tag);
    CHECK_FALSE(release_version(tag));
}

TEST_CASE("a release is newer only when its numbers are, in order", "[update]") {
    CHECK(newer_release("0.2.0", "0.2.1"));
    CHECK(newer_release("0.2.0", "v0.3.0"));
    CHECK(newer_release("0.2.9", "0.10.0"));
    CHECK(newer_release("0.9.9", "1.0.0"));
    CHECK(newer_release("0.0.0", "0.2.0"));
    // Components compare as numbers, however long.
    CHECK(newer_release("0.999999999999999999999999.0", "0.1000000000000000000000000.0"));
    CHECK(newer_release("1.0.0", "10.0.0"));
    CHECK_FALSE(newer_release("0.2.0", "0.2.0"));
    CHECK_FALSE(newer_release("0.0.0", "0.0.0"));
    CHECK_FALSE(newer_release("0.2.1", "0.2.0"));
    CHECK_FALSE(newer_release("10.0.0", "9.0.0"));
    CHECK_FALSE(newer_release("not a version", "0.3.0"));
    CHECK_FALSE(newer_release("0.2.0", "not a version"));
}
