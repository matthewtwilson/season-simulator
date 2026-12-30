#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "../test_helpers.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using test_support::TempFile;
using test_support::runProcess;
using test_support::splitLines;

namespace {

std::vector<std::string> splitCsv(const std::string& line) {
    std::vector<std::string> cells;
    std::istringstream is(line);
    std::string cell;
    while (std::getline(is, cell, ',')) {
        cells.push_back(cell);
    }
    return cells;
}

} // namespace

TEST_CASE("season-simulator runs NHL inline Settings with OT/SO finishes and weighted resolution", "[acceptance][nhl]") {
    const std::string schedule =
        "Settings\n"
        "preset=nhl\n"
        "tie_stage.1=overtime,0.42,0.38,0.20,OT_WIN,OT_LOSS,counts_goals=true\n"
        "tie_stage.2=shootout,0.52,0.48,0.00,SO_WIN,SO_LOSS,counts_goals=false\n"
        "\n"
        "Teams\n"
        "Bruins\n"
        "Leafs\n"
        "Rangers\n"
        "Panthers\n"
        "\n"
        "Season\n"
        "Leafs,Bruins,2,3,OT\n"
        "Panthers,Rangers,2,3,SO\n"
        "Rangers,Bruins,1,4\n"
        "Panthers,Leafs,3,2\n"
        "Bruins,Leafs\n"
        "Rangers,Panthers\n"
        "Bruins,Rangers\n"
        "Leafs,Panthers\n";

    TempFile tf(schedule, "nhl_sched_");
    const int runs = 200;
    auto res = runProcess(SEASON_SIMULATOR_EXE_PATH, {tf.string(), std::to_string(runs), "--seed", "9001"});
    REQUIRE(res.exitCode == 0);

    auto lines = splitLines(res.out);
    CHECK(lines[1] == "Total League Games: 8");
    CHECK(lines[2] == "League Games Played: 4");
    CHECK(lines[3] == "Teams: 4");
    CHECK(lines[4] == "Team Season Length: 4");

    size_t recordHeaderIdx = 0;
    size_t posHeaderIdx = 0;
    for (size_t i = 6; i < lines.size(); ++i) {
        if (lines[i] == "Team,1,2,3,4,") {
            posHeaderIdx = i;
        } else if (recordHeaderIdx == 0 && lines[i].rfind("Team,", 0) == 0) {
            recordHeaderIdx = i;
        }
    }
    REQUIRE(recordHeaderIdx > 6);
    REQUIRE(posHeaderIdx > recordHeaderIdx);

    for (size_t i = recordHeaderIdx + 1; i < recordHeaderIdx + 5; ++i) {
        auto cells = splitCsv(lines[i]);
        int sum = 0;
        for (size_t c = 1; c < cells.size(); ++c) {
            if (!cells[c].empty()) sum += std::stoi(cells[c]);
        }
        CHECK(sum == runs);
    }

    for (size_t i = posHeaderIdx + 1; i < posHeaderIdx + 5; ++i) {
        auto cells = splitCsv(lines[i]);
        double pctSum = 0.0;
        for (size_t c = 1; c <= 4; ++c) {
            auto s = cells[c];
            REQUIRE(!s.empty());
            REQUIRE(s.back() == '%');
            s.pop_back();
            pctSum += std::stod(s);
        }
        CHECK(pctSum == Catch::Approx(100.0).margin(0.3));
    }
}

TEST_CASE("season-simulator --config overrides inline Settings and --output writes to file", "[acceptance][nhl]") {
    const std::string schedule =
        "Settings\n"
        "preset=clubsoccer\n"
        "\n"
        "Teams\n"
        "Bruins\n"
        "Leafs\n"
        "\n"
        "Season\n"
        "Leafs,Bruins,2,3,OT\n";

    const std::string extCfg =
        "preset=nhl\n"
        "output_position_buckets=false\n";

    TempFile schedFile(schedule, "nhl_override_sched_");
    TempFile cfgFile(extCfg, "nhl_override_cfg_");
    TempFile outFile("", "nhl_override_out_");

    auto res = runProcess(SEASON_SIMULATOR_EXE_PATH, {
        schedFile.string(), "5",
        "--config", cfgFile.string(),
        "--output", outFile.string()
    });
    REQUIRE(res.exitCode == 0);
    CHECK(res.out.empty());

    std::ifstream in(outFile.path());
    std::ostringstream ss;
    ss << in.rdbuf();
    const std::string fileOutput = ss.str();

    // NHL points: Bruins OTW=2, Leafs OTL=1; position table disabled by override
    CHECK(fileOutput.find("Team,1,2,") != std::string::npos);
    CHECK(fileOutput.find("Bruins,0,5,") != std::string::npos);
    CHECK(fileOutput.find("Leafs,5,0,") != std::string::npos);
    CHECK(fileOutput.find("100.0%") == std::string::npos);
}

TEST_CASE("season-simulator applies NHL odd-game home-drop H2H end-to-end", "[acceptance][nhl]") {
    const std::string tiedSchedule =
        "Settings\n"
        "preset=nhl\n"
        "tiebreakers=head_to_head_nhl\n"
        "final_fallback=alphabetical\n"
        "\n"
        "Teams\n"
        "Bruins\n"
        "Leafs\n"
        "Rangers\n"
        "\n"
        "Season\n"
        "Leafs,Bruins,1,3\n"       // Bruins +2 (2) [EXCLUDED odd game]
        "Leafs,Bruins,3,2\n"       // Leafs +2 (2)
        "Bruins,Leafs,2,1,OT\n"    // Bruins +2 (4), Leafs +1 (3)
        "Rangers,Bruins,3,1\n"     // Rangers +2 (2), Bruins +0 (4)
        "Rangers,Leafs,2,1,OT\n";  // Rangers +2 (4), Leafs +1 (4)

    TempFile tf(tiedSchedule, "nhl_odd_h2h_");
    auto res = runProcess(SEASON_SIMULATOR_EXE_PATH, {tf.string(), "5", "--seed", "1"});
    REQUIRE(res.exitCode == 0);

    // Among {Bruins, Leafs, Rangers} all at 4 pts:
    // Bruins vs Leafs (drop Game 1): Leafs 3 pts (2 GP), Bruins 2 pts (2 GP)
    // Rangers vs Bruins (1 game, Bruins hosted -> odd game dropped! 0 GP)
    // Rangers vs Leafs (1 game, Leafs hosted -> odd game dropped! 0 GP)
    // So Leafs lead H2H with 3/4 = 0.75 vs Bruins 2/4 = 0.50 vs Rangers 0.0 -> Leafs finish 1st!
    CHECK(res.out.find("Leafs,100.0%,0.0%,0.0%,") != std::string::npos);
    CHECK(res.out.find("Bruins,0.0%,100.0%,0.0%,") != std::string::npos);
    CHECK(res.out.find("Rangers,0.0%,0.0%,100.0%,") != std::string::npos);
}
