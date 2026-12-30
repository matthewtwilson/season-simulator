#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <common/simulator.h>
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

std::string stripTimingLine(const std::string& output) {
    auto lines = splitLines(output);
    std::ostringstream oss;
    for (const auto& line : lines) {
        if (line.rfind("Ran in ", 0) == 0) {
            continue;
        }
        oss << line << "\n";
    }
    return oss.str();
}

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

TEST_CASE("season-simulator clubsoccer preset produces exact points and position tables", "[acceptance][clubsoccer]") {
    const std::string input =
        "Teams\n"
        "Arsenal\n"
        "Chelsea\n"
        "Liverpool\n"
        "\n"
        "Season\n"
        "Chelsea,Arsenal,1,2\n"
        "Liverpool,Arsenal,0,0\n"
        "Liverpool,Chelsea,1,3\n";

    TempFile tf(input, "soccer_det_");
    auto res = runProcess(SEASON_SIMULATOR_EXE_PATH, {tf.string(), "4", "--preset", "clubsoccer"});
    REQUIRE(res.exitCode == 0);

    const std::string expected =
        "PPG: 2.33333\n"
        "Total League Games: 3\n"
        "League Games Played: 3\n"
        "Teams: 3\n"
        "Team Season Length: 2\n"
        "Team Name,PFPG,PAPG\n"
        "Arsenal,1,0.5\n"
        "Chelsea,2,1.5\n"
        "Liverpool,0.5,1.5\n"
        "Team,1,3,4,\n"
        "Arsenal,0,0,4,\n"
        "Chelsea,0,4,0,\n"
        "Liverpool,4,0,0,\n"
        "\n"
        "Team,1,2,3,\n"
        "Arsenal,100.0%,0.0%,0.0%,\n"
        "Chelsea,0.0%,100.0%,0.0%,\n"
        "Liverpool,0.0%,0.0%,100.0%,\n";

    CHECK(stripTimingLine(res.out) == expected);
}

TEST_CASE("season-simulator clubsoccer preset runs sample_clubsoccer.txt with valid sums", "[acceptance][clubsoccer]") {
    const auto samplePath = (std::filesystem::path(PROJECT_SOURCE_DIR) / "sample_clubsoccer.txt").string();
    const int runs = 200;
    auto res = runProcess(SEASON_SIMULATOR_EXE_PATH, {samplePath, std::to_string(runs), "--preset", "clubsoccer", "--seed", "123"});
    REQUIRE(res.exitCode == 0);

    auto lines = splitLines(res.out);
    REQUIRE(lines.size() >= 18);
    CHECK(lines[1] == "Total League Games: 12");
    CHECK(lines[2] == "League Games Played: 4");
    CHECK(lines[3] == "Teams: 4");
    CHECK(lines[4] == "Team Season Length: 6");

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
        REQUIRE(cells.size() >= 2);
        int sum = 0;
        for (size_t c = 1; c < cells.size(); ++c) {
            if (!cells[c].empty()) {
                sum += std::stoi(cells[c]);
            }
        }
        CHECK(sum == runs);
    }

    for (size_t i = posHeaderIdx + 1; i < posHeaderIdx + 5; ++i) {
        auto cells = splitCsv(lines[i]);
        REQUIRE(cells.size() >= 5);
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

TEST_CASE("season-simulator clubsoccer preset seeded run is reproducible including zero-goal team", "[acceptance][clubsoccer]") {
    const std::string schedule =
        "Teams\n"
        "Bulldogs\n"
        "Legends\n"
        "MASC\n"
        "Panthers\n"
        "Northwest\n"
        "\n"
        "Season\n"
        "Northwest,Bulldogs,0,3\n"
        "Panthers,Legends,0,1\n"
        "MASC,Panthers,3,1\n"
        "Northwest,Legends,0,3\n"
        "Legends,Bulldogs,1,1\n"
        "Northwest,MASC\n"
        "Bulldogs,Legends\n"
        "Panthers,Bulldogs\n"
        "Northwest,Panthers\n";

    TempFile tf(schedule, "soccer_zero_goal_");

    auto r1 = runProcess(SEASON_SIMULATOR_EXE_PATH, {tf.string(), "200", "--preset", "clubsoccer", "--seed", "42"});
    auto r2 = runProcess(SEASON_SIMULATOR_EXE_PATH, {tf.string(), "200", "--preset", "clubsoccer", "--seed", "42"});
    REQUIRE(r1.exitCode == 0);
    REQUIRE(r2.exitCode == 0);
    CHECK(stripTimingLine(r1.out) == stripTimingLine(r2.out));
    CHECK(r1.out.find("Teams: 5") != std::string::npos);
    CHECK(r1.out.find("Team,1,2,3,4,5,") != std::string::npos);
}
