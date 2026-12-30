#include <catch2/catch_test_macros.hpp>

#include <common/simulator.h>
#include <nfl/simulator.h>
#include <clubsoccer/simulator.h>
#include "../test_helpers.h"

#include <fstream>
#include <string>

using test_support::TempFile;
using test_support::captureStreams;
using test_support::splitLines;

namespace {

template <typename SimType>
test_support::CapturedStreams runSeeded(const std::string& input, unsigned long long runs, unsigned int seedVal) {
    TempFile tf(input);
    std::ifstream infile(tf.path());
    REQUIRE(infile.is_open());
    SimType sim(infile);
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

    auto first = runSeeded<SIMULATOR::simulator>(input, 50, 12345u);
    auto second = runSeeded<SIMULATOR::simulator>(input, 50, 12345u);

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

    auto res = runSeeded<SIMULATOR::simulator>(input, 1, 7u);
    CHECK(res.err.find("One or more invalid team: Ghost,Alpha,5,3") != std::string::npos);
    CHECK(res.err.find("unimplemented") != std::string::npos);
    CHECK(res.out.find("Total League Games: 1") != std::string::npos);
    CHECK(res.out.find("League Games Played: 1") != std::string::npos);
    // Alpha won 1-0, Beta lost 0-1
    CHECK(res.out.find("Team,0-1,1-0,") != std::string::npos);
    CHECK(res.out.find("Alpha,0,1,") != std::string::npos);
    CHECK(res.out.find("Beta,1,0,") != std::string::npos);
}

TEST_CASE("NFL simulator computes W-L-T record buckets accurately", "[unit][simulator][nfl]") {
    const std::string input =
        "Teams\n"
        "A\n"
        "B\n"
        "C\n"
        "D\n"
        "\n"
        "Season\n"
        "A,B,20,20\n"  // tie: A=0-0-1, B=0-0-1
        "C,D,14,28\n"  // D win: C=0-1-0, D=1-0-0
        "A,C,24,10\n"  // A win: A=1-0-1 (bucket 3 -> 1-0-1), C=0-2-0 (bucket 0 -> 0-2)
        "B,D,17,10\n"; // B win: B=1-0-1 (bucket 3 -> 1-0-1), D=1-1-0 (bucket 2 -> 1-1)

    auto res = runSeeded<SIMULATOR::NFL::simulator>(input, 1, 99u);
    CHECK(res.out.find("Team,0-2,1-1,1-0-1,") != std::string::npos);
    CHECK(res.out.find("A,0,0,1,") != std::string::npos);
    CHECK(res.out.find("B,0,0,1,") != std::string::npos);
    CHECK(res.out.find("D,0,1,0,") != std::string::npos);
    CHECK(res.out.find("C,1,0,0,") != std::string::npos);
}

TEST_CASE("ClubSoccer tiebreakers resolve ties in documented priority order", "[unit][simulator][clubsoccer]") {
    SECTION("1. Two-team tie broken by Head-to-Head even with worse GD") {
        // Alpha beats Beta 1-0 (H2H favors Alpha), loses to Gamma 0-3 (Alpha: 3 pts, GD -2)
        // Beta beats Gamma 5-0 (Beta: 3 pts, GD +4)
        // Gamma beats Alpha 3-0 (Gamma: 3 pts? No, make Gamma have 6 pts by beating Delta)
        // Keep exactly 2 teams tied on 3 pts: Alpha and Beta!
        // Alpha beats Beta 1-0, loses to Gamma 0-4 -> Alpha 3 pts, GD -3
        // Beta loses to Alpha 0-1, beats Delta 5-0 -> Beta 3 pts, GD +4
        // Gamma beats Alpha 4-0, beats Delta 2-0 -> Gamma 6 pts
        // Delta loses to Beta 0-5, loses to Gamma 0-2 -> Delta 0 pts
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

        auto res = runSeeded<SIMULATOR::CLUBSOCCER::simulator>(input, 1, 1u);
        // Gamma 1st (6 pts), Alpha 2nd (3 pts, H2H over Beta), Beta 3rd (3 pts, GD +4), Delta 4th (0 pts)
        CHECK(res.out.find("Gamma,100.0%,0.0%,0.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("Alpha,0.0%,100.0%,0.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("Beta,0.0%,0.0%,100.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("Delta,0.0%,0.0%,0.0%,100.0%,") != std::string::npos);
    }

    SECTION("2. Two-team tie with drawn H2H broken by Goal Differential") {
        // Alpha vs Beta draw 1-1; Alpha beats Gamma 3-0 (GD +3), Beta beats Gamma 1-0 (GD +1)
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

        auto res = runSeeded<SIMULATOR::CLUBSOCCER::simulator>(input, 1, 1u);
        CHECK(res.out.find("Alpha,100.0%,0.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("Beta,0.0%,100.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("Gamma,0.0%,0.0%,100.0%,") != std::string::npos);
    }

    SECTION("3. Equal H2H and GD broken by Goals For") {
        // Alpha vs Beta 0-0; Alpha beats Gamma 4-2 (GD +2, GF 4); Beta beats Gamma 2-0 (GD +2, GF 2)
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

        auto res = runSeeded<SIMULATOR::CLUBSOCCER::simulator>(input, 1, 1u);
        CHECK(res.out.find("Alpha,100.0%,0.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("Beta,0.0%,100.0%,0.0%,") != std::string::npos);
    }

    SECTION("4. Equal H2H, GD, and GF broken by Wins") {
        // Alpha: beats Gamma 1-0, loses to Delta 1-2, loses to Echo 1-1? Wait:
        // Need equal pts=3, equal H2H (never played or drew), equal GD=0, equal GF=3, different wins!
        // Alpha: 1W-0D-2L -> 3 pts; scores: beat Gamma 2-0, lost to Delta 1-2, lost to Echo 0-1 => GF=3, GA=3, GD=0, W=1
        // Beta:  0W-3D-0L -> 3 pts; scores: drew Gamma 1-1, drew Delta 1-1, drew Echo 1-1 => GF=3, GA=3, GD=0, W=0
        // Make Gamma, Delta, Echo finish with different points so only Alpha & Beta tie at 3 pts!
        // Gamma: lost to Alpha 0-2, drew Beta 1-1, beat Delta 1-0, beat Echo 1-0 -> 7 pts
        // Delta: beat Alpha 2-1, drew Beta 1-1, lost to Gamma 0-1, beat Echo 1-0 -> 7 pts
        // Echo:  beat Alpha 1-0, drew Beta 1-1, lost to Gamma 0-1, lost to Delta 0-1 -> 4 pts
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

        auto res = runSeeded<SIMULATOR::CLUBSOCCER::simulator>(input, 1, 1u);
        // Gamma & Delta at 7 pts (1st/2nd), Echo at 4 pts (3rd), Alpha (1W) 4th, Beta (0W) 5th
        CHECK(res.out.find("Alpha,0.0%,0.0%,0.0%,100.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("Beta,0.0%,0.0%,0.0%,0.0%,100.0%,") != std::string::npos);
    }

    SECTION("5. Equal H2H, GD, GF, and Wins broken by GD + Shutouts") {
        // Alpha & Beta never play each other (H2H 0-0), both 1W-1D-0L = 4 pts, GF=2, GA=1, GD=+1, W=1:
        // Alpha: beat Gamma 2-0 (shutout!), drew Delta 0-1? Wait need 1W-1D:
        // Alpha: beat Gamma 1-0 (shutout), drew Delta 1-1 => GF=2, GA=1, GD=+1, W=1, Shutouts=1
        // Beta:  beat Gamma 2-1 (no shutout), drew Delta 0-0 (shutout!) -> same shutouts!
        // Make Alpha have 2 shutouts and Beta have 0 shutouts:
        // Alpha: beat Gamma 2-0 (SO), drew Delta 0-0 (SO) => 4 pts, GF=2, GA=0, GD=+2
        // Need same GA=1 so GD=+1:
        // Alpha (1W-1D-1L = 4 pts): beat Gamma 2-0 (SO), drew Delta 0-0 (SO), lost Echo 0-1 => GF=2, GA=1, GD=+1, W=1, SO=2
        // Beta  (1W-1D-1L = 4 pts): beat Gamma 2-1 (no SO), drew Delta 1-1? Wait GF=3 then.
        // Try:
        // Alpha: beat Gamma 2-0 (SO), drew Delta 0-0 (SO), lost Echo 0-2 => GF=2, GA=2, GD=0, W=1, SO=2
        // Beta:  beat Gamma 2-1 (0 SO), drew Delta 0-0 (1 SO), lost Echo 0-1 => GF=2, GA=2, GD=0, W=1, SO=1
        // Gamma: lost Alpha 0-2, lost Beta 1-2, lost Delta 0-1, lost Echo 0-1 -> 0 pts
        // Delta: drew Alpha 0-0, drew Beta 0-0, beat Gamma 1-0, beat Echo 2-0 -> 8 pts
        // Echo:  beat Alpha 2-0, beat Beta 1-0, beat Gamma 1-0, lost Delta 0-2 -> 9 pts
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

        auto res = runSeeded<SIMULATOR::CLUBSOCCER::simulator>(input, 1, 1u);
        // Echo 1st (9), Delta 2nd (8), Alpha 3rd (4 pts, 2 SO), Beta 4th (4 pts, 1 SO), Gamma 5th (0)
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

        auto res = runSeeded<SIMULATOR::CLUBSOCCER::simulator>(input, 1, 1u);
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

        auto res = runSeeded<SIMULATOR::CLUBSOCCER::simulator>(input, 1, 1u);
        CHECK(res.out.find("North\nTeam,1,2,\n") != std::string::npos);
        CHECK(res.out.find("N1,100.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("N2,0.0%,100.0%,") != std::string::npos);
        CHECK(res.out.find("South\nTeam,1,2,\n") != std::string::npos);
        CHECK(res.out.find("S1,100.0%,0.0%,") != std::string::npos);
        CHECK(res.out.find("S2,0.0%,100.0%,") != std::string::npos);
    }
}
