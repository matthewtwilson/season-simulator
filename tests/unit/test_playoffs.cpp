#include <catch2/catch_test_macros.hpp>

#include <common/conference.h>
#include <common/config.h>
#include <common/division.h>
#include <common/game.h>
#include <common/playoffs.h>
#include <common/team.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace SIMULATOR;

TEST_CASE("expandHomePattern and PlayoffConfig resolve home patterns and series lengths", "[unit][playoffs]") {
    CHECK(expandHomePattern("2-2-1-1-1") == "HHAAHAH");
    CHECK(expandHomePattern("2-3-2") == "HHAAAHH");
    CHECK(expandHomePattern("2-2-1") == "HHAAH");
    CHECK(expandHomePattern("hah") == "HAH");
    CHECK(expandHomePattern("N") == "N");

    CHECK_THROWS_AS(expandHomePattern(""), std::invalid_argument);
    CHECK_THROWS_AS(expandHomePattern("0-2"), std::invalid_argument);
    CHECK_THROWS_AS(expandHomePattern("HXA"), std::invalid_argument);

    PlayoffConfig pc;
    pc.seriesLengths = {3, 5, 7};
    pc.neutralFinal = true;
    CHECK(pc.bestOfForRound(0) == 3);
    CHECK(pc.bestOfForRound(1) == 5);
    CHECK(pc.bestOfForRound(2) == 7);
    CHECK(pc.bestOfForRound(5) == 7); // repeats last round length

    CHECK(pc.homePatternForRound(0, 3, false) == "HAH");
    CHECK(pc.homePatternForRound(1, 5, false) == "HHAAH");
    CHECK(pc.homePatternForRound(2, 7, false) == "HHAAHAH");
    CHECK(pc.homePatternForRound(2, 7, true) == "NNNNNNN");
}

TEST_CASE("buildStandardBracketOrder produces standard tournament pairings", "[unit][playoffs]") {
    CHECK(buildStandardBracketOrder(1) == std::vector<std::size_t>{0});
    CHECK(buildStandardBracketOrder(2) == std::vector<std::size_t>{0, 1});
    CHECK(buildStandardBracketOrder(4) == std::vector<std::size_t>{0, 3, 1, 2});
    CHECK(buildStandardBracketOrder(8) == std::vector<std::size_t>{0, 7, 3, 4, 1, 6, 2, 5});
}

TEST_CASE("simulatePostseason handles byes, reseeding, best-of-N patterns, and neutral finals", "[unit][playoffs]") {
    SECTION("6-team reseeded bracket gives top 2 byes and reseeds after upsets") {
        std::vector<std::unique_ptr<team>> storage;
        std::vector<team*> teams;
        for (int i = 1; i <= 6; ++i) {
            storage.push_back(std::make_unique<team>("Seed" + std::to_string(i)));
            teams.push_back(storage.back().get());
        }

        LeagueConfig cfg = LeagueConfig::makePreset("base");
        cfg.playoffs.enabled = true;
        cfg.playoffs.totalQualifiersPerConference = 6;
        cfg.playoffs.reseedEachRound = true;
        cfg.playoffs.seriesLengths = {1, 1, 1};
        cfg.playoffs.neutralFinal = true;

        std::vector<std::unique_ptr<conference>> confs;
        std::vector<std::unique_ptr<division>> divs;
        auto st = computePlayoffStructure(cfg, teams, confs, divs);
        REQUIRE(st.maxSeedsPerBracket == 6);
        REQUIRE(st.totalRounds == 3);
        for (auto* t : teams) t->initializePlayoffBuckets(st.maxSeedsPerBracket, st.totalRounds);

        // Track matchups played:
        // Round 1: Seed3 vs Seed6 (have Seed6 upset!) and Seed4 vs Seed5 (Seed4 wins)
        // Round 2 (reseeded!): Seed1 MUST play Seed6 (lowest remaining), Seed2 plays Seed4!
        // Final (neutral): Seed1 vs Seed2 with neutral == true!
        std::vector<std::tuple<std::string, std::string, bool>> matchups;
        std::vector<const game*> noPlayed;

        PlayoffContext ctx{
            cfg,
            teams,
            confs,
            divs,
            noPlayed,
            [](std::vector<team*>&, bool) { /* already ordered Seed1..Seed6 */ },
            [&](team* home, team* away, bool neutral) -> team* {
                matchups.emplace_back(home->getName(), away->getName(), neutral);
                if (home->getName() == "Seed3" && away->getName() == "Seed6") return away; // upset!
                return home;
            }
        };

        team* champ = simulatePostseason(ctx, st);
        REQUIRE(champ == teams[0]); // Seed1 wins Finals
        REQUIRE(matchups.size() == 5);
        // Round 1 (byes for Seed1, Seed2)
        CHECK(matchups[0] == std::make_tuple("Seed3", "Seed6", false));
        CHECK(matchups[1] == std::make_tuple("Seed4", "Seed5", false));
        // Round 2 (reseeded!)
        CHECK(matchups[2] == std::make_tuple("Seed1", "Seed6", false));
        CHECK(matchups[3] == std::make_tuple("Seed2", "Seed4", false));
        // Finals (neutral!)
        CHECK(matchups[4] == std::make_tuple("Seed1", "Seed2", true));

        // Seed1 & Seed2 reached Round 2 via bye, Finals, and Seed1 won championship
        CHECK(teams[0]->getRoundBuckets()[1] == 1);
        CHECK(teams[0]->getRoundBuckets()[2] == 1);
        CHECK(teams[0]->getChampionships() == 1);
        CHECK(teams[5]->getRoundBuckets()[1] == 1); // Seed6 reached Round 2 via upset
        CHECK(teams[2]->getRoundBuckets()[1] == 0); // Seed3 eliminated in Round 1
    }

    SECTION("Best-of-7 series follows 2-2-1-1-1 home pattern and advances partially played Postseason games") {
        std::vector<std::unique_ptr<team>> storage;
        std::vector<team*> teams;
        storage.push_back(std::make_unique<team>("High"));
        storage.push_back(std::make_unique<team>("Low"));
        teams.push_back(storage[0].get());
        teams.push_back(storage[1].get());

        LeagueConfig cfg = LeagueConfig::makePreset("nhl");
        cfg.playoffs.enabled = true;
        cfg.playoffs.qualifiersPerDivision = 0;
        cfg.playoffs.totalQualifiersPerConference = 2;
        cfg.playoffs.seriesLengths = {7};
        cfg.playoffs.defaultHomePattern = "HHAAHAH";
        cfg.playoffs.neutralFinal = false;

        std::vector<std::unique_ptr<conference>> confs;
        std::vector<std::unique_ptr<division>> divs;
        auto st = computePlayoffStructure(cfg, teams, confs, divs);
        for (auto* t : teams) t->initializePlayoffBuckets(st.maxSeedsPerBracket, st.totalRounds);

        // Pre-played Postseason Games 1-3: Low leads series 2-1
        auto g1 = std::make_unique<game>(teams[0], teams[1], 1, 3, false); // Low wins G1
        g1->setPlayed(true);
        auto g2 = std::make_unique<game>(teams[0], teams[1], 4, 2, false); // High wins G2
        g2->setPlayed(true);
        auto g3 = std::make_unique<game>(teams[1], teams[0], 3, 2, false); // Low wins G3
        g3->setPlayed(true);
        std::vector<const game*> played = {g1.get(), g2.get(), g3.get()};

        // Simulate remaining games starting at index 3 (Game 4: A, Game 5: H, Game 6: A, Game 7: H)
        // Have High win G4, Low win G5 (3-2 Low), High win G6 (3-3), High win G7 (4-3 High)!
        std::vector<std::string> hosts;
        int simCount = 0;
        PlayoffContext ctx{
            cfg,
            teams,
            confs,
            divs,
            played,
            [](std::vector<team*>&, bool) {},
            [&](team* home, team* away, bool neutral) -> team* {
                CHECK_FALSE(neutral);
                hosts.push_back(home->getName());
                ++simCount;
                if (simCount == 2) return teams[1]; // Low wins G5
                return teams[0];                    // High wins G4, G6, G7
            }
        };

        team* champ = simulatePostseason(ctx, st);
        CHECK(champ == teams[0]);
        // Game 4 = Low home, Game 5 = High home, Game 6 = Low home, Game 7 = High home
        CHECK(hosts == std::vector<std::string>{"Low", "High", "Low", "High"});
    }
}
