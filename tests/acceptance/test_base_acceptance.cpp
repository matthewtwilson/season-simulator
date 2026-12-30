#include <catch2/catch_test_macros.hpp>

#include <common/simulator.h>
#include "../test_helpers.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using test_support::TempFile;
using test_support::captureStreams;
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

TEST_CASE("season-simulator returns non-zero and prints usage on missing arguments", "[acceptance][base]") {
    auto res = runProcess(SEASON_SIMULATOR_EXE_PATH, {});
    CHECK(res.exitCode == 1);
    CHECK(res.err.find("usage:") != std::string::npos);
    CHECK(res.out.empty());
}

TEST_CASE("season-simulator base preset produces exact output for completed season", "[acceptance][base]") {
    const std::string input =
        "Teams\n"
        "Eagles\n"
        "Hawks\n"
        "Falcons\n"
        "\n"
        "Season\n"
        "Hawks,Eagles,10,20\n"
        "Falcons,Eagles,14,28\n"
        "Falcons,Hawks,7,21\n";

    TempFile tf(input, "base_det_");
    auto res = runProcess(SEASON_SIMULATOR_EXE_PATH, {tf.string(), "5", "--preset", "base"});
    REQUIRE(res.exitCode == 0);

    const std::string expected =
        "PPG: 33.3333\n"
        "Total League Games: 3\n"
        "League Games Played: 3\n"
        "Teams: 3\n"
        "Team Season Length: 2\n"
        "Team Name,PFPG,PAPG\n"
        "Eagles,24,12\n"
        "Hawks,15.5,13.5\n"
        "Falcons,10.5,24.5\n"
        "Team,0-2,1-1,2-0,\n"
        "Eagles,0,0,5,\n"
        "Hawks,0,5,0,\n"
        "Falcons,5,0,0,\n";

    CHECK(stripTimingLine(res.out) == expected);
}

TEST_CASE("season-simulator base preset runs sample_input.txt with valid record bucket totals", "[acceptance][base]") {
    const auto samplePath = (std::filesystem::path(PROJECT_SOURCE_DIR) / "sample_input.txt").string();
    const int runs = 100;
    auto res = runProcess(SEASON_SIMULATOR_EXE_PATH, {samplePath, std::to_string(runs), "--seed", "2026"});
    REQUIRE(res.exitCode == 0);

    auto lines = splitLines(res.out);
    REQUIRE(lines.size() >= 20);
    CHECK(lines[0] == "PPG: 46.75");
    CHECK(lines[1] == "Total League Games: 12");
    CHECK(lines[2] == "League Games Played: 4");
    CHECK(lines[3] == "Teams: 8");
    CHECK(lines[4] == "Team Season Length: 3");
    CHECK(lines[5] == "Team Name,PFPG,PAPG");

    size_t tableHeaderIdx = 0;
    for (size_t i = 6; i < lines.size(); ++i) {
        if (lines[i].rfind("Team,", 0) == 0) {
            tableHeaderIdx = i;
            break;
        }
    }
    REQUIRE(tableHeaderIdx > 6);

    int teamsCounted = 0;
    for (size_t i = tableHeaderIdx + 1; i < lines.size(); ++i) {
        if (lines[i].empty() || lines[i].rfind("Ran in ", 0) == 0) {
            break;
        }
        auto cells = splitCsv(lines[i]);
        REQUIRE(cells.size() >= 2);
        int sum = 0;
        for (size_t c = 1; c < cells.size(); ++c) {
            if (!cells[c].empty()) {
                sum += std::stoi(cells[c]);
            }
        }
        CHECK(sum == runs);
        ++teamsCounted;
    }
    CHECK(teamsCounted == 8);
}

TEST_CASE("season-simulator --seed flag guarantees deterministic CLI output", "[acceptance][base]") {
    const auto samplePath = (std::filesystem::path(PROJECT_SOURCE_DIR) / "sample_input.txt").string();

    auto r1 = runProcess(SEASON_SIMULATOR_EXE_PATH, {samplePath, "200", "--seed", "2026"});
    auto r2 = runProcess(SEASON_SIMULATOR_EXE_PATH, {samplePath, "200", "--seed", "2026"});
    REQUIRE(r1.exitCode == 0);
    REQUIRE(r2.exitCode == 0);
    CHECK(stripTimingLine(r1.out) == stripTimingLine(r2.out));
    CHECK(r1.out.find("Team,0-3,1-2,2-1,3-0,") != std::string::npos);
}
