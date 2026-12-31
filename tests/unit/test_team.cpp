#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <common/team.h>
#include <stdexcept>
#include <vector>

using SIMULATOR::team;

TEST_CASE("team initializes with expected default state", "[unit][team]") {
    SECTION("Standard 2-outcome team") {
        team t("Ravens", 2);
        CHECK(t.getName() == "Ravens");
        CHECK(t.getResults() == std::vector<unsigned int>{0, 0});
        CHECK(t.getProjectedResults() == std::vector<unsigned int>{0, 0});
        CHECK(t.getPointsFor() == 0);
        CHECK(t.getPointsAgainst() == 0);
        CHECK(t.getProjectedPointsFor() == 0);
        CHECK(t.getProjectedPointsAgainst() == 0);
        CHECK(t.getGamesPlayed() == 0);
        CHECK(t.getProjectedGamesPlayed() == 0);
        CHECK(t.getRealShutouts() == 0);
        CHECK(t.getProjectedShutouts() == 0);
        CHECK(t.getRecordBuckets().empty());
        CHECK(t.getPositionBuckets().empty());
    }

    SECTION("Boundary constructor values: empty name and zero outcomes") {
        team t("", 0);
        CHECK(t.getName().empty());
        CHECK(t.getResults().empty());
        CHECK(t.getProjectedResults().empty());
    }

    SECTION("Multi-outcome team (e.g. 5 outcomes)") {
        team t("Bruins", 5);
        CHECK(t.getResults().size() == 5);
        CHECK(t.getProjectedResults().size() == 5);
    }
}

TEST_CASE("team tracks real games, points, and shutouts", "[unit][team]") {
    team t("Arsenal", 3);

    SECTION("Nominal games with and without shutouts") {
        t.addGame(3, 0);
        CHECK(t.getPointsFor() == 3);
        CHECK(t.getPointsAgainst() == 0);
        CHECK(t.getRealShutouts() == 1);

        t.addGame(1, 2);
        CHECK(t.getPointsFor() == 4);
        CHECK(t.getPointsAgainst() == 2);
        CHECK(t.getRealShutouts() == 1);

        // 0-0 draw counts as a shutout (pa == 0)
        t.addGame(0, 0);
        CHECK(t.getPointsFor() == 4);
        CHECK(t.getPointsAgainst() == 2);
        CHECK(t.getRealShutouts() == 2);
    }

    SECTION("Large point totals") {
        t.addGame(1000, 999);
        t.addGame(500, 0);
        CHECK(t.getPointsFor() == 1500);
        CHECK(t.getPointsAgainst() == 999);
        CHECK(t.getRealShutouts() == 1);
    }
}

TEST_CASE("team addResult and addProjectedResult accumulate and validate size", "[unit][team]") {
    team t("Chiefs", 3);

    SECTION("Valid accumulation of real and projected results") {
        std::vector<unsigned int> win = {1, 0, 0};
        std::vector<unsigned int> loss = {0, 1, 0};
        std::vector<unsigned int> tie = {0, 0, 1};

        t.addResult(win);
        t.addResult(tie);
        t.addResult(win);
        CHECK(t.getResults() == std::vector<unsigned int>{2, 0, 1});
        CHECK(t.getGamesPlayed() == 3);

        t.addProjectedResult(loss);
        t.addProjectedResult(win);
        CHECK(t.getProjectedResults() == std::vector<unsigned int>{1, 1, 0});
        CHECK(t.getProjectedGamesPlayed() == 2);
        // Real results untouched
        CHECK(t.getResults() == std::vector<unsigned int>{2, 0, 1});
        CHECK(t.getGamesPlayed() == 3);
    }

    SECTION("Mismatched vector sizes throw runtime_error and preserve state") {
        auto badSize = GENERATE(std::vector<unsigned int>{},
                                std::vector<unsigned int>{1},
                                std::vector<unsigned int>{1, 0},
                                std::vector<unsigned int>{1, 0, 0, 0});

        CHECK_THROWS_AS(t.addResult(badSize), std::runtime_error);
        CHECK(t.getGamesPlayed() == 0);
        CHECK(t.getResults() == std::vector<unsigned int>{0, 0, 0});

        CHECK_THROWS_AS(t.addProjectedResult(badSize), std::runtime_error);
        CHECK(t.getProjectedGamesPlayed() == 0);
        CHECK(t.getProjectedResults() == std::vector<unsigned int>{0, 0, 0});
    }
}

TEST_CASE("team cleanupProjections resets only projected fields", "[unit][team]") {
    team t("Legends", 3);
    std::vector<unsigned int> win = {1, 0, 0};
    std::vector<unsigned int> tie = {0, 0, 1};

    t.addGame(2, 0);
    t.addResult(win);
    t.initializeRecordBuckets(4);
    t.incrementRecordBucket(3);
    t.initializePositionBuckets(3);
    t.incrementPositionBucket(0);

    t.addProjectedGoals(4, 0);
    t.addProjectedGoals(1, 3);
    t.addProjectedResult(win);
    t.addProjectedResult(tie);

    REQUIRE(t.getProjectedPointsFor() == 5);
    REQUIRE(t.getProjectedPointsAgainst() == 3);
    REQUIRE(t.getProjectedShutouts() == 1);
    REQUIRE(t.getProjectedGamesPlayed() == 2);

    t.cleanupProjections();

    // Projected fields cleared
    CHECK(t.getProjectedResults() == std::vector<unsigned int>{0, 0, 0});
    CHECK(t.getProjectedGamesPlayed() == 0);
    CHECK(t.getProjectedPointsFor() == 0);
    CHECK(t.getProjectedPointsAgainst() == 0);
    CHECK(t.getProjectedShutouts() == 0);

    // Real fields & buckets preserved
    CHECK(t.getResults() == std::vector<unsigned int>{1, 0, 0});
    CHECK(t.getGamesPlayed() == 1);
    CHECK(t.getPointsFor() == 2);
    CHECK(t.getPointsAgainst() == 0);
    CHECK(t.getRealShutouts() == 1);
    CHECK(t.getRecordBuckets()[3] == 1);
    CHECK(t.getPositionBuckets()[0] == 1);
}

TEST_CASE("team record and position buckets handle boundaries and reinitialization", "[unit][team]") {
    team t("Bulldogs", 2);

    SECTION("Record buckets boundary indices") {
        t.initializeRecordBuckets(5);
        REQUIRE(t.getRecordBuckets() == std::vector<unsigned int>{0, 0, 0, 0, 0});
        t.incrementRecordBucket(0);
        t.incrementRecordBucket(4);
        t.incrementRecordBucket(4);
        CHECK(t.getRecordBuckets() == std::vector<unsigned int>{1, 0, 0, 0, 2});
    }

    SECTION("Position buckets boundary indices and reinitialization") {
        t.initializePositionBuckets(3);
        t.incrementPositionBucket(0);
        t.incrementPositionBucket(2);
        CHECK(t.getPositionBuckets() == std::vector<unsigned int>{1, 0, 1});

        // Reinitializing resets counts via assign()
        t.initializePositionBuckets(2);
        CHECK(t.getPositionBuckets() == std::vector<unsigned int>{0, 0});
    }

    SECTION("Zero-size bucket initialization") {
        t.initializeRecordBuckets(0);
        t.initializePositionBuckets(0);
        CHECK(t.getRecordBuckets().empty());
        CHECK(t.getPositionBuckets().empty());
    }
}

TEST_CASE("team tracks typed outcomes, touchdowns, and manual rating", "[unit][team]") {
    team t("Chiefs"); // default kOutcomeCount = 7

    t.addOutcome(SIMULATOR::Outcome::RegWin);
    t.addOutcome(SIMULATOR::Outcome::OtLoss);
    t.addProjectedOutcome(SIMULATOR::Outcome::OtWin);
    t.addProjectedOutcome(SIMULATOR::Outcome::SoLoss);

    CHECK(t.getOutcomeCount(SIMULATOR::Outcome::RegWin) == 1);
    CHECK(t.getOutcomeCount(SIMULATOR::Outcome::OtLoss) == 1);
    CHECK(t.getProjectedOutcomeCount(SIMULATOR::Outcome::OtWin) == 1);
    CHECK(t.getProjectedOutcomeCount(SIMULATOR::Outcome::SoLoss) == 1);
    CHECK(t.getTotalOutcomeCount(SIMULATOR::Outcome::OtWin) == 1);
    CHECK(t.getGamesPlayed() == 2);
    CHECK(t.getProjectedGamesPlayed() == 2);

    t.addTouchdowns(3, 1);
    t.addProjectedTouchdowns(4, 2);
    CHECK(t.getTouchdownsFor() == 3);
    CHECK(t.getTouchdownsAgainst() == 1);
    CHECK(t.getProjectedTouchdownsFor() == 4);
    CHECK(t.getProjectedTouchdownsAgainst() == 2);

    CHECK_FALSE(t.getManualRating().has_value());
    t.setManualRating(0.72);
    REQUIRE(t.getManualRating().has_value());
    CHECK(*t.getManualRating() == 0.72);

    t.cleanupProjections();
    CHECK(t.getProjectedTouchdownsFor() == 0);
    CHECK(t.getProjectedTouchdownsAgainst() == 0);
    CHECK(t.getTouchdownsFor() == 3);
    CHECK(t.getTouchdownsAgainst() == 1);
    CHECK(t.getProjectedOutcomeCount(SIMULATOR::Outcome::OtWin) == 0);
    CHECK(t.getOutcomeCount(SIMULATOR::Outcome::RegWin) == 1);
}

TEST_CASE("team copyRealStateFrom and mergeAccumulatedBucketsFrom preserve and sum stats", "[unit][team]") {
    team orig("Blues");
    orig.addGame(4, 1);
    orig.addPreseasonGame(3, 2);
    orig.addOutcome(SIMULATOR::Outcome::RegWin);
    orig.addTouchdowns(2, 1);
    orig.setManualRating(0.62);
    orig.initializeRecordBuckets(4);
    orig.initializePositionBuckets(3);
    orig.initializePlayoffBuckets(2, 2);

    team w1("Blues");
    w1.copyRealStateFrom(orig);
    CHECK(w1.getPointsFor() == 4);
    CHECK(w1.getPreseasonPointsFor() == 3);
    CHECK(w1.getOutcomeCount(SIMULATOR::Outcome::RegWin) == 1);
    CHECK(w1.getTouchdownsFor() == 2);
    REQUIRE(w1.getManualRating().has_value());
    CHECK(*w1.getManualRating() == 0.62);

    w1.incrementRecordBucket(2);
    w1.incrementPositionBucket(0);
    w1.incrementPlayoffBerth();
    w1.incrementSeedBucket(0);
    w1.incrementRoundReached(1);
    w1.incrementChampionships();

    team w2("Blues");
    w2.copyRealStateFrom(orig);
    w2.incrementRecordBucket(2);
    w2.incrementRecordBucket(3);
    w2.incrementPositionBucket(1);
    w2.incrementPlayoffBerth();
    w2.incrementSeedBucket(1);

    orig.mergeAccumulatedBucketsFrom(w1);
    orig.mergeAccumulatedBucketsFrom(w2);

    CHECK(orig.getRecordBuckets() == std::vector<unsigned int>{0, 0, 2, 1});
    CHECK(orig.getPositionBuckets() == std::vector<unsigned int>{1, 1, 0});
    CHECK(orig.getPlayoffBerths() == 2);
    CHECK(orig.getChampionships() == 1);
    CHECK(orig.getSeedBuckets() == std::vector<unsigned int>{1, 1});
    CHECK(orig.getRoundBuckets() == std::vector<unsigned int>{0, 1});
}
