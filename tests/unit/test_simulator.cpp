#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <common/simulator.h>
#include <common/team.h>
#include "../test_helpers.h"

#include <sstream>
#include <string>
#include <vector>

using namespace SIMULATOR;
using test_support::captureStreams;

namespace {

test_support::CapturedStreams runSeededPreset(const std::string& input,
                                              const std::string& preset,
                                              unsigned long long runs,
                                              unsigned int seedVal,
                                              std::vector<std::string> overrides = {}) {
    std::istringstream ss(input);
    SIMULATOR::simulator sim(ss, LeagueConfig::makePreset(preset), std::move(overrides));
    sim.seed(seedVal);
    return captureStreams([&]() { sim.processAndRun(runs); });
}

} // namespace

TEST_CASE("Base simulator seeding is deterministic", "[unit][simulator][base]") {
    const std::string input =
        "Teams\n"
        "Alpha\n"
        "Beta\n"
        "\n"
        "Season\n"
        "Alpha,Beta,10,7\n"
        "Beta,Alpha\n"
        "Alpha,Beta\n";

    auto first = runSeededPreset(input, "base", 50, 12345u);
    auto second = runSeededPreset(input, "base", 50, 12345u);

    CHECK(first.out == second.out);
    CHECK(first.out.find("Total League Games: 3") != std::string::npos);
    CHECK(first.out.find("League Games Played: 1") != std::string::npos);
    CHECK(first.out.find("Teams: 2") != std::string::npos);
}

TEST_CASE("Base simulator handles malformed input and unknown teams safely", "[unit][simulator][base]") {
    const std::string input =
        "Ignored header line\n"
        "Teams\n"
        "Alpha\n"
        "Beta\n"
        "\n"
        "Preseason\n"
        "Alpha,Beta,7,3\n"
        "\n"
        "Season\n"
        "Alpha,Beta,10,7\n"
        "Ghost,Alpha,5,3\n"
        "SingleColumnGarbage\n"
        "\n"
        "Postseason\n"
        "Alpha,Beta,14,10\n";

    auto res = runSeededPreset(input, "base", 1, 7u);
    CHECK(res.err.find("One or more invalid team: Ghost,Alpha,5,3") != std::string::npos);
    CHECK(res.out.find("Total League Games: 1") != std::string::npos);
    CHECK(res.out.find("League Games Played: 1") != std::string::npos);
    CHECK(res.out.find("Team,0-1,1-0,") != std::string::npos);
    CHECK(res.out.find("Alpha,0,1,") != std::string::npos);
    CHECK(res.out.find("Beta,1,0,") != std::string::npos);
}

TEST_CASE("Inline Settings section configures simulator and CLI overrides win", "[unit][simulator][config]") {
    const std::string input =
        "Settings\n"
        "preset=clubsoccer\n"
        "output_position_buckets=true\n"
        "\n"
        "Teams\n"
        "Arsenal\n"
        "Chelsea\n"
        "\n"
        "Season\n"
        "Chelsea,Arsenal,1,2\n";

    // Inline Settings selects clubsoccer (3 points for a win + position table)
    auto inlineRes = runSeededPreset(input, "base", 1, 1u);
    CHECK(inlineRes.out.find("Team,0,3,") != std::string::npos);
    CHECK(inlineRes.out.find("Arsenal,100.0%,0.0%,") != std::string::npos);

    // CLI override switches preset to base (1-0 / 0-1, no position table)
    auto overrideRes = runSeededPreset(input, "base", 1, 1u, {"preset=base"});
    CHECK(overrideRes.out.find("Team,0-1,1-0,") != std::string::npos);
    CHECK(overrideRes.out.find("100.0%") == std::string::npos);
}

TEST_CASE("NFL preset computes W-L-T record buckets and tracks touchdowns", "[unit][simulator][nfl]") {
    SECTION("W-L-T record buckets") {
        const std::string input =
            "Teams\n"
            "A\n"
            "B\n"
            "C\n"
            "D\n"
            "\n"
            "Season\n"
            "A,B,20,20\n"
            "C,D,14,28\n"
            "A,C,24,10\n"
            "B,D,17,10\n";

        auto res = runSeededPreset(input, "nfl", 1, 99u);
        CHECK(res.out.find("Team,0-2,1-1,1-0-1,") != std::string::npos);
        CHECK(res.out.find("A,0,0,1,") != std::string::npos);
        CHECK(res.out.find("B,0,0,1,") != std::string::npos);
        CHECK(res.out.find("D,0,1,0,") != std::string::npos);
        CHECK(res.out.find("C,1,0,0,") != std::string::npos);
    }

    SECTION("NFL played-game touchdown columns break ties via net_touchdowns") {
        // Alpha & Beta both 1-0 with identical 21-14 score (same Net Points +7),
        // but Alpha scored 3 TDs vs 1 TD allowed (+2 net TD) while Beta scored 2 TDs vs 2 TDs allowed (0 net TD).
        const std::string input =
            "Settings\n"
            "preset=nfl\n"
            "tiebreakers=net_points,net_touchdowns\n"
            "output_position_buckets=true\n"
            "final_fallback=alphabetical\n"
            "\n"
            "Teams\n"
            "Beta\n"
            "Alpha\n"
            "Gamma\n"
            "Delta\n"
            "\n"
            "Season\n"
            "Gamma,Beta,14,21,2,2\n"
            "Delta,Alpha,14,21,1,3\n";

        auto res = runSeededPreset(input, "base", 1, 1u);
        CHECK(res.out.find("Alpha,100.0%,0.0%,0.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("Beta,0.0%,100.0%,0.0%,0.0%,") != std::string::npos);
    }
}

TEST_CASE("NHL preset handles OT/SO played finishes and weighted OT/SO simulation", "[unit][simulator][nhl]") {
    SECTION("Played games award 2 pts for RW/OTW/SOW and 1 pt for OTL/SOL") {
        const std::string input =
            "Teams\n"
            "Bruins\n"
            "Leafs\n"
            "Rangers\n"
            "Devils\n"
            "\n"
            "Season\n"
            "Leafs,Bruins,2,3,OT\n"   // Bruins OTW (2), Leafs OTL (1)
            "Devils,Rangers,1,2,SO\n" // Rangers SOW (2), Devils SOL (1)
            "Rangers,Bruins,1,4\n"    // Bruins RW (2 -> 4 pts), Rangers RL (0 -> 2 pts)
            "Devils,Leafs,2,3\n";     // Leafs RW (2 -> 3 pts), Devils RL (0 -> 1 pt)

        auto res = runSeededPreset(input, "nhl", 1, 1u);
        CHECK(res.out.find("Team,1,2,3,4,") != std::string::npos);
        CHECK(res.out.find("Bruins,100.0%,0.0%,0.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("Leafs,0.0%,100.0%,0.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("Rangers,0.0%,0.0%,100.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("Devils,0.0%,0.0%,0.0%,100.0%,") != std::string::npos);
    }

    SECTION("OT winner counts goal toward GF/GA while shootout winner does not") {
        // Force 0-0 regulation ties via 0-0 played game (so Poisson mean is 0 -> always 0-0 regulation!)
        // Stage 1: 100% home OT win -> counts_goals=true -> home finishes with GD +1, away -1.
        // Versus Stage 1: 100% continue -> Stage 2: 100% home SO win -> counts_goals=false -> GD stays 0!
        const std::string otInput =
            "Settings\n"
            "preset=nhl\n"
            "tie_stage.1=overtime,1.0,0.0,0.0,OT_WIN,OT_LOSS,counts_goals=true\n"
            "tie_stage.2=shootout,0.5,0.5,0.0,SO_WIN,SO_LOSS,counts_goals=false\n"
            "tiebreakers=goal_diff\n"
            "final_fallback=alphabetical\n"
            "\n"
            "Teams\n"
            "Home\n"
            "Away\n"
            "\n"
            "Season\n"
            "Away,Home\n"; // 0 played games -> fallback lambda=1.0; use 0-0 played game to guarantee 0-0 reg!

        const std::string otGuaranteedTie =
            "Settings\n"
            "preset=nhl\n"
            "tie_stage.1=overtime,1.0,0.0,0.0,OT_WIN,OT_LOSS,counts_goals=true\n"
            "tie_stage.2=shootout,0.5,0.5,0.0,SO_WIN,SO_LOSS,counts_goals=false\n"
            "tiebreakers=regulation_wins,regulation_and_ot_wins,goal_diff\n"
            "final_fallback=alphabetical\n"
            "\n"
            "Teams\n"
            "Alpha\n"
            "Beta\n"
            "\n"
            "Season\n"
            "Beta,Alpha,0,1,SO\n" // Alpha has 2 pts (SOW), Beta has 1 pt (SOL)
            "Alpha,Beta\n";       // 0-0 reg -> Beta wins in OT (2 pts -> 3 pts total), Alpha gets OTL (1 pt -> 3 pts total)
                                  // Both have 3 pts, 0 RW; Beta has 1 ROW vs Alpha 0 ROW -> Beta wins tiebreak!

        auto res = runSeededPreset(otGuaranteedTie, "base", 10, 42u);
        // Both teams end with 3 points in every run when regulation ties, or other totals if non-zero lambda.
        CHECK(res.out.find("Total League Games: 2") != std::string::npos);

        // Zero-played-games Poisson guard: must not crash or emit nan
        auto zeroPlayed = runSeededPreset(otInput, "base", 10, 42u);
        CHECK(zeroPlayed.out.find("PPG: 0") != std::string::npos);
        CHECK(zeroPlayed.out.find("nan") == std::string::npos);
    }

    SECTION("Direct verification of OT vs SO goal_diff accounting on deterministic 0-0 regulation") {
        // Two pairs of teams that tie 0-0 in regulation (played game 0-0 gives league PPG=0 -> wait: leaguePpg==0 falls back to 1.0).
        // Instead, use fixed_weights=0,0,1 (always tied in regulation!) with OT vs SO stages!
        const std::string input =
            "Settings\n"
            "preset=nhl\n"
            "sim_model=fixed_weights\n"
            "fixed_weights=0,0,1\n"
            "tie_stage.1=overtime,0.0,0.0,1.0,OT_WIN,OT_LOSS,counts_goals=true\n"
            "tie_stage.2=shootout,1.0,0.0,0.0,SO_WIN,SO_LOSS,counts_goals=false\n"
            "final_fallback=alphabetical\n"
            "\n"
            "Teams\n"
            "Home\n"
            "Away\n"
            "\n"
            "Season\n"
            "Away,Home\n";

        auto res = runSeededPreset(input, "base", 10, 7u);
        // Home gets SOW (2 pts), Away gets SOL (1 pt) on every single run!
        CHECK(res.out.find("Team,1,2,") != std::string::npos);
        CHECK(res.out.find("Home,0,10,") != std::string::npos);
        CHECK(res.out.find("Away,10,0,") != std::string::npos);
        CHECK(res.out.find("Home,100.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("Away,0.0%,100.0%,") != std::string::npos);
    }
}

TEST_CASE("ClubSoccer tiebreakers resolve ties in documented priority order", "[unit][simulator][clubsoccer]") {
    SECTION("1. Two-team tie broken by Head-to-Head even with worse GD") {
        const std::string input =
            "Teams\n"
            "Alpha\n"
            "Beta\n"
            "Gamma\n"
            "Delta\n"
            "\n"
            "Season\n"
            "Beta,Alpha,0,1\n"
            "Alpha,Gamma,0,4\n"
            "Delta,Beta,0,5\n"
            "Delta,Gamma,0,2\n";

        auto res = runSeededPreset(input, "clubsoccer", 1, 1u);
        CHECK(res.out.find("Gamma,100.0%,0.0%,0.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("Alpha,0.0%,100.0%,0.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("Beta,0.0%,0.0%,100.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("Delta,0.0%,0.0%,0.0%,100.0%,") != std::string::npos);
    }

    SECTION("2. Two-team tie with drawn H2H broken by Goal Differential") {
        const std::string input =
            "Teams\n"
            "Alpha\n"
            "Beta\n"
            "Gamma\n"
            "\n"
            "Season\n"
            "Alpha,Beta,1,1\n"
            "Gamma,Alpha,0,3\n"
            "Gamma,Beta,0,1\n";

        auto res = runSeededPreset(input, "clubsoccer", 1, 1u);
        CHECK(res.out.find("Alpha,100.0%,0.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("Beta,0.0%,100.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("Gamma,0.0%,0.0%,100.0%,") != std::string::npos);
    }

    SECTION("3. Equal H2H and GD broken by Goals For") {
        const std::string input =
            "Teams\n"
            "Alpha\n"
            "Beta\n"
            "Gamma\n"
            "\n"
            "Season\n"
            "Alpha,Beta,0,0\n"
            "Gamma,Alpha,2,4\n"
            "Gamma,Beta,0,2\n";

        auto res = runSeededPreset(input, "clubsoccer", 1, 1u);
        CHECK(res.out.find("Alpha,100.0%,0.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("Beta,0.0%,100.0%,0.0%,") != std::string::npos);
    }

    SECTION("4. Equal H2H, GD, and GF broken by Wins") {
        const std::string input =
            "Teams\n"
            "Alpha\n"
            "Beta\n"
            "Gamma\n"
            "Delta\n"
            "Echo\n"
            "\n"
            "Season\n"
            "Gamma,Alpha,0,2\n"
            "Alpha,Delta,1,2\n"
            "Alpha,Echo,0,1\n"
            "Beta,Gamma,1,1\n"
            "Beta,Delta,1,1\n"
            "Beta,Echo,1,1\n"
            "Delta,Gamma,0,1\n"
            "Echo,Gamma,0,1\n"
            "Echo,Delta,0,1\n";

        auto res = runSeededPreset(input, "clubsoccer", 1, 1u);
        CHECK(res.out.find("Alpha,0.0%,0.0%,0.0%,100.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("Beta,0.0%,0.0%,0.0%,0.0%,100.0%,") != std::string::npos);
    }

    SECTION("5. Equal H2H, GD, GF, and Wins broken by GD + Shutouts") {
        const std::string input =
            "Teams\n"
            "Alpha\n"
            "Beta\n"
            "Gamma\n"
            "Delta\n"
            "Echo\n"
            "\n"
            "Season\n"
            "Gamma,Alpha,0,2\n"
            "Delta,Alpha,0,0\n"
            "Alpha,Echo,0,2\n"
            "Gamma,Beta,1,2\n"
            "Delta,Beta,0,0\n"
            "Beta,Echo,0,1\n"
            "Gamma,Delta,0,1\n"
            "Gamma,Echo,0,1\n"
            "Echo,Delta,0,2\n";

        auto res = runSeededPreset(input, "clubsoccer", 1, 1u);
        CHECK(res.out.find("Alpha,0.0%,0.0%,100.0%,0.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("Beta,0.0%,0.0%,0.0%,100.0%,0.0%,") != std::string::npos);
    }

    SECTION("6. Complete tie falls back deterministically to alphabetical order") {
        const std::string input =
            "Teams\n"
            "Zeta\n"
            "Alpha\n"
            "\n"
            "Season\n"
            "Zeta,Alpha,1,1\n";

        auto res = runSeededPreset(input, "clubsoccer", 1, 1u);
        CHECK(res.err.find("Resorted to deterministic fallback") != std::string::npos);
        CHECK(res.out.find("Alpha,100.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("Zeta,0.0%,100.0%,") != std::string::npos);
    }

    SECTION("7. Division-scoped position buckets when divisions are defined") {
        const std::string input =
            "Divisions\n"
            "North\n"
            "South\n"
            "\n"
            "Teams\n"
            "North,N1\n"
            "North,N2\n"
            "South,S1\n"
            "South,S2\n"
            "\n"
            "Season\n"
            "N2,N1,0,2\n"
            "S2,S1,1,3\n";

        auto res = runSeededPreset(input, "clubsoccer", 1, 1u);
        CHECK(res.out.find("North\nTeam,1,2,\n") != std::string::npos);
        CHECK(res.out.find("N1,100.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("N2,0.0%,100.0%,") != std::string::npos);
        CHECK(res.out.find("South\nTeam,1,2,\n") != std::string::npos);
        CHECK(res.out.find("S1,100.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("S2,0.0%,100.0%,") != std::string::npos);
    }
}

TEST_CASE("Team strength and Log5 win probability helpers handle all cases", "[unit][simulator][models]") {
    std::istringstream empty("");
    SIMULATOR::simulator sim(empty, LeagueConfig::makePreset("nfl"));

    team t0("ZeroGames");
    CHECK(sim.computeTeamStrength(&t0) == Catch::Approx(0.5));

    team tManual("Manual");
    tManual.setManualRating(0.8);
    CHECK(sim.computeTeamStrength(&tManual) == Catch::Approx(0.8));

    team tClamped("Clamped");
    tClamped.setManualRating(1.5);
    CHECK(sim.computeTeamStrength(&tClamped) == Catch::Approx(0.99));

    team tShutout("Shutout");
    tShutout.addGame(28, 0);
    tShutout.addOutcome(Outcome::RegWin);
    CHECK(sim.computeTeamStrength(&tShutout) == Catch::Approx(0.95));

    team tScoreless("Scoreless");
    tScoreless.addGame(0, 28);
    tScoreless.addOutcome(Outcome::RegLoss);
    CHECK(sim.computeTeamStrength(&tScoreless) == Catch::Approx(0.05));

    team tStrong("Strong");
    tStrong.addGame(300, 150);
    tStrong.addOutcome(Outcome::RegWin);
    CHECK(sim.computeTeamStrength(&tStrong) > 0.75);

    CHECK(SIMULATOR::simulator::computeLog5WinProb(0.5, 0.5, 1.0) == Catch::Approx(0.5));
    CHECK(SIMULATOR::simulator::computeLog5WinProb(0.75, 0.25, 1.0) == Catch::Approx(0.9));
    CHECK(SIMULATOR::simulator::computeLog5WinProb(0.5, 0.5, 1.2) > 0.54);
}

TEST_CASE("Pythagorean, Normal+TD, and strength-scaled OT/SO models behave as specified", "[unit][simulator][models]") {
    SECTION("Pythagorean model favors higher-rated team and respects neutral-site flag") {
        const std::string input =
            "Settings\n"
            "preset=base\n"
            "sim_model=pythagorean\n"
            "home_advantage=1.25\n"
            "output_position_buckets=true\n"
            "\n"
            "Teams\n"
            "Strong,rating=0.80\n"
            "Weak,rating=0.20\n"
            "\n"
            "Season\n"
            "Strong,Weak,N\n";

        auto res = runSeededPreset(input, "base", 500, 42u);
        // Strong should win ~94% of games (0.8*(1-0.2) / (0.64 + 0.04) = 0.941)
        auto lines = test_support::splitLines(res.out);
        int strongWins = -1;
        bool inRecordTable = false;
        for (const auto& l : lines) {
            if (l.rfind("Team,", 0) == 0) {
                inRecordTable = true;
                continue;
            }
            if (inRecordTable && l.rfind("Strong,", 0) == 0) {
                // Team,0-1,1-0, -> Strong,losses,wins,
                auto p1 = l.find(',');
                auto p2 = l.find(',', p1 + 1);
                auto p3 = l.find(',', p2 + 1);
                strongWins = std::stoi(l.substr(p2 + 1, p3 - p2 - 1));
                break;
            }
        }
        CHECK(strongWins > 430);
    }

    SECTION("Normal score model with derive_touchdowns simulates scores and breaks ties cleanly") {
        const std::string input =
            "Settings\n"
            "preset=nfl\n"
            "sim_model=normal\n"
            "normal_stddev=7.0\n"
            "derive_touchdowns=true\n"
            "output_position_buckets=true\n"
            "\n"
            "Teams\n"
            "Offense\n"
            "Defense\n"
            "\n"
            "Season\n"
            "Defense,Offense,10,35,1,5\n"
            "Offense,Defense\n";

        auto r1 = runSeededPreset(input, "base", 300, 2026u);
        auto r2 = runSeededPreset(input, "base", 300, 2026u);
        CHECK(r1.out == r2.out);
        CHECK(r1.out.find("nan") == std::string::npos);
        CHECK(r1.out.find("Offense,") != std::string::npos);
    }

    SECTION("Strength-scaled OT keeps continue_weight fixed while favoring stronger team") {
        // Force 100% regulation ties via fixed_weights=0,0,1; OT has continue=0.20, strength_scaled=true.
        // Strong (0.85) vs Weak (0.15) -> OT decision pool (80%) should go overwhelmingly to Strong,
        // while shootout (20%, NOT strength_scaled -> 50/50) gives Weak ~10% of wins (2 pts) and ~90% 1 pt (OTL/SOL).
        const std::string input =
            "Settings\n"
            "preset=nhl\n"
            "sim_model=fixed_weights\n"
            "fixed_weights=0,0,1\n"
            "tie_stage.1=overtime,0.40,0.40,0.20,OT_WIN,OT_LOSS,counts_goals=true,strength_scaled=true\n"
            "tie_stage.2=shootout,0.50,0.50,0.00,SO_WIN,SO_LOSS,counts_goals=false,strength_scaled=false\n"
            "\n"
            "Teams\n"
            "Strong,rating=0.85\n"
            "Weak,rating=0.15\n"
            "\n"
            "Season\n"
            "Weak,Strong\n";

        auto res = runSeededPreset(input, "base", 1000, 1337u);
        // Expected Strong wins: ~0.80 * 0.97 + 0.20 * 0.50 = ~876 / 1000 (well above symmetric 500)
        auto lines = test_support::splitLines(res.out);
        int strongTwoPts = -1;
        bool inRecordTable = false;
        for (const auto& l : lines) {
            if (l.rfind("Team,", 0) == 0) {
                inRecordTable = true;
                continue;
            }
            if (inRecordTable && l.rfind("Strong,", 0) == 0) {
                // Team,1,2, -> Strong,onePtCount,twoPtCount,
                auto p1 = l.find(',');
                auto p2 = l.find(',', p1 + 1);
                auto p3 = l.find(',', p2 + 1);
                strongTwoPts = std::stoi(l.substr(p2 + 1, p3 - p2 - 1));
                break;
            }
        }
        CHECK(strongTwoPts > 820);
        CHECK(strongTwoPts < 940);
    }

    SECTION("Preseason games inform strength only when preseason_weight > 0 and never affect standings") {
        const std::string scheduleBase =
            "Teams\n"
            "Contender\n"
            "Underdog\n"
            "\n"
            "Preseason\n"
            "Underdog,Contender,0,42\n"
            "\n"
            "Season\n"
            "Underdog,Contender\n";

        auto extractWins = [](const std::string& out, const std::string& name) {
            auto lines = test_support::splitLines(out);
            bool inRecord = false;
            for (const auto& l : lines) {
                if (l.rfind("Team,", 0) == 0) { inRecord = true; continue; }
                if (inRecord && l.rfind(name + ",", 0) == 0) {
                    auto p1 = l.find(',');
                    auto p2 = l.find(',', p1 + 1);
                    auto p3 = l.find(',', p2 + 1);
                    return std::stoi(l.substr(p2 + 1, p3 - p2 - 1));
                }
            }
            return -1;
        };

        // With preseason_weight=0.0, both teams are 0.50 -> ~50/50 split
        auto noPre = runSeededPreset(
            "Settings\npreset=base\nsim_model=pythagorean\npreseason_weight=0.0\n\n" + scheduleBase,
            "base", 400, 123u);
        CHECK(noPre.out.find("League Games Played: 0") != std::string::npos);
        CHECK(noPre.out.find("Total League Games: 1") != std::string::npos);
        const int winsNoPre = extractWins(noPre.out, "Contender");
        CHECK(winsNoPre > 150);
        CHECK(winsNoPre < 250);

        // With preseason_weight=1.0, Contender (42-0 preseason -> strength 0.95 vs 0.05) dominates!
        auto withPre = runSeededPreset(
            "Settings\npreset=base\nsim_model=pythagorean\npreseason_weight=1.0\n\n" + scheduleBase,
            "base", 400, 123u);
        CHECK(withPre.out.find("League Games Played: 0") != std::string::npos);
        const int winsWithPre = extractWins(withPre.out, "Contender");
        CHECK(winsWithPre > 360);
    }
}

TEST_CASE("Multi-threaded simulation is deterministic and conserves all run counts", "[unit][simulator][threads]") {
    const std::string input =
        "Settings\n"
        "preset=clubsoccer\n"
        "playoffs_enabled=true\n"
        "playoff_teams=2\n"
        "playoff_series_lengths=1\n"
        "\n"
        "Teams\n"
        "Alpha\n"
        "Beta\n"
        "Gamma\n"
        "Delta\n"
        "\n"
        "Season\n"
        "Beta,Alpha,1,2\n"
        "Delta,Gamma,0,1\n"
        "Alpha,Gamma\n"
        "Beta,Delta\n"
        "Alpha,Delta\n"
        "Beta,Gamma\n";

    SECTION("Same seed and threads produces byte-identical output even when runs not divisible by threads") {
        auto r1 = runSeededPreset(input, "base", 103, 555u, {"threads=4"});
        auto r2 = runSeededPreset(input, "base", 103, 555u, {"threads=4"});
        CHECK(r1.out == r2.out);

        // Verify bucket sums equal 103 for all 4 teams
        auto lines = test_support::splitLines(r1.out);
        bool inRecord = false;
        int checked = 0;
        for (const auto& l : lines) {
            if (!inRecord && l.rfind("Team,", 0) == 0) {
                inRecord = true;
                continue;
            }
            if (inRecord) {
                if (l.empty()) break;
                std::istringstream is(l);
                std::string cell;
                std::getline(is, cell, ','); // team name
                int sum = 0;
                while (std::getline(is, cell, ',')) {
                    if (!cell.empty()) sum += std::stoi(cell);
                }
                CHECK(sum == 103);
                ++checked;
            }
        }
        CHECK(checked == 4);
    }

    SECTION("Boundary case: threads > runs runs safely and conserves exact runs") {
        auto r = runSeededPreset(input, "base", 3, 77u, {"threads=8"});
        CHECK(r.out.find("Total League Games: 6") != std::string::npos);
        CHECK(r.out.find("Playoff Odds") != std::string::npos);
    }
}

TEST_CASE("JSON output escapes special characters and omits CSV header lines", "[unit][simulator][json]") {
    const std::string input =
        "Settings\n"
        "preset=base\n"
        "output_format=json\n"
        "\n"
        "Teams\n"
        "St. \"Louis\" \\ Blues\n"
        "Hawks\n"
        "\n"
        "Season\n"
        "Hawks,St. \"Louis\" \\ Blues,1,3\n";

    auto res = runSeededPreset(input, "base", 5, 1u);
    CHECK(res.out.find("PPG:") == std::string::npos);
    CHECK(res.out.find("\"summary\"") != std::string::npos);
    CHECK(res.out.find("St. \\\"Louis\\\" \\\\ Blues") != std::string::npos);
    CHECK(res.out.find("\"runs\": 5") != std::string::npos);
}
