#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <common/game.h>
#include <common/team.h>
#include <vector>

using SIMULATOR::game;
using SIMULATOR::team;

TEST_CASE("game default constructor initializes empty pointers and vectors", "[unit][game]") {
    game g;
    CHECK(g.getHome() == nullptr);
    CHECK(g.getAway() == nullptr);
    CHECK(g.getResult().empty());
    CHECK(g.getProbability().empty());
}

TEST_CASE("game constructor sets outcome vector from home and away points", "[unit][game]") {
    team home("HomeTeam", 3);
    team away("AwayTeam", 3);

    SECTION("Home win sets {1, 0, 0}") {
        game g(&home, &away, 24, 17, false);
        CHECK(g.getHome() == &home);
        CHECK(g.getAway() == &away);
        CHECK(g.getResult() == game::result{1.0, 0.0, 0.0});
    }

    SECTION("Away win sets {0, 1, 0}") {
        game g(&home, &away, 1, 3, false);
        CHECK(g.getHome() == &home);
        CHECK(g.getAway() == &away);
        CHECK(g.getResult() == game::result{0.0, 1.0, 0.0});
    }

    SECTION("Tie (including 0-0 and non-zero tie) sets {0, 0, 1}") {
        auto pts = GENERATE(0u, 1u, 21u);
        game g(&home, &away, pts, pts, false);
        CHECK(g.getResult() == game::result{0.0, 0.0, 1.0});
    }

    SECTION("Preseason flag and null team pointers do not crash") {
        game g(nullptr, nullptr, 10, 7, true);
        CHECK(g.getHome() == nullptr);
        CHECK(g.getAway() == nullptr);
        CHECK(g.getResult() == game::result{1.0, 0.0, 0.0});
    }
}

TEST_CASE("game setResult and setProbability store and overwrite values", "[unit][game]") {
    team home("A", 3);
    team away("B", 3);
    game g(&home, &away, 0, 0, false);

    game::result probs = {0.49, 0.49, 0.02};
    g.setProbability(probs);
    CHECK(g.getProbability() == probs);

    game::result updatedProbs = {1.5, 1.2};
    g.setProbability(updatedProbs);
    CHECK(g.getProbability() == updatedProbs);

    game::result emptyVec = {};
    g.setProbability(emptyVec);
    CHECK(g.getProbability().empty());

    game::result customRes = {0.0, 1.0, 0.0};
    g.setResult(customRes);
    CHECK(g.getResult() == customRes);
}
