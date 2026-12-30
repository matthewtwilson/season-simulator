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

TEST_CASE("season-simulator nfl preset produces exact output for completed season with ties", "[acceptance][nfl]") {
    const std::string input =
        "Conferences\n"
        "AFC\n"
        "\n"
        "Divisions\n"
        "AFC,AFC East\n"
        "\n"
        "Teams\n"
        "AFC East,Bills\n"
        "AFC East,Dolphins\n"
        "AFC East,Jets\n"
        "AFC East,Patriots\n"
        "\n"
        "Season\n"
        "Dolphins,Bills,17,24\n"
        "Patriots,Jets,14,14\n"
        "Jets,Bills,10,27\n"
        "Patriots,Dolphins,20,23\n";

    TempFile tf(input, "nfl_det_");
    auto res = runProcess(SEASON_SIMULATOR_EXE_PATH, {tf.string(), "10", "--preset", "nfl"});
    REQUIRE(res.exitCode == 0);

    const std::string expected =
        "PPG: 37.25\n"
        "Total League Games: 4\n"
        "League Games Played: 4\n"
        "Teams: 4\n"
        "Team Season Length: 2\n"
        "Team Name,PFPG,PAPG\n"
        "Bills,25.5,13.5\n"
        "Dolphins,20,22\n"
        "Jets,12,20.5\n"
        "Patriots,17,18.5\n"
        // Jets beat Patriots on NFL Step 6 (Strength of Schedule: 0.625 vs 0.375)
        "Team,0-1-1,1-1,2-0,\n"
        "Bills,0,0,10,\n"
        "Dolphins,0,10,0,\n"
        "Jets,10,0,0,\n"
        "Patriots,10,0,0,\n";

    CHECK(stripTimingLine(res.out) == expected);
}

TEST_CASE("season-simulator nfl normal+TD model runs end-to-end with deterministic seeding", "[acceptance][nfl]") {
    const std::string input =
        "Settings\n"
        "preset=nfl\n"
        "sim_model=normal\n"
        "normal_stddev=10.5\n"
        "derive_touchdowns=true\n"
        "output_position_buckets=true\n"
        "\n"
        "Conferences\n"
        "AFC\n"
        "\n"
        "Divisions\n"
        "AFC,AFC East\n"
        "\n"
        "Teams\n"
        "AFC East,Bills\n"
        "AFC East,Dolphins\n"
        "AFC East,Jets\n"
        "AFC East,Patriots\n"
        "\n"
        "Season\n"
        "Dolphins,Bills,17,28,2,4\n"
        "Patriots,Jets,14,20,2,2\n"
        "Bills,Dolphins\n"
        "Jets,Patriots\n"
        "Bills,Jets\n"
        "Dolphins,Patriots\n";

    TempFile tf(input, "nfl_normal_");
    auto r1 = runProcess(SEASON_SIMULATOR_EXE_PATH, {tf.string(), "200", "--seed", "2026"});
    auto r2 = runProcess(SEASON_SIMULATOR_EXE_PATH, {tf.string(), "200", "--seed", "2026"});
    REQUIRE(r1.exitCode == 0);
    REQUIRE(r2.exitCode == 0);
    const std::string normalized = stripTimingLine(r1.out);
    CHECK(normalized == stripTimingLine(r2.out));
    CHECK(normalized.find("AFC East\nTeam,1,2,3,4,\n") != std::string::npos);
}

TEST_CASE("season-simulator nfl preset runs sample_input.txt end-to-end with valid bucket sums", "[acceptance][nfl]") {
    const auto samplePath = (std::filesystem::path(PROJECT_SOURCE_DIR) / "sample_input.txt").string();
    const int runs = 200;
    auto res = runProcess(SEASON_SIMULATOR_EXE_PATH, {samplePath, std::to_string(runs), "--preset", "nfl", "--seed", "77"});
    REQUIRE(res.exitCode == 0);

    auto lines = splitLines(res.out);
    REQUIRE(lines.size() >= 20);
    CHECK(lines[0] == "PPG: 46.75");
    CHECK(lines[1] == "Total League Games: 12");
    CHECK(lines[2] == "League Games Played: 4");
    CHECK(lines[3] == "Teams: 8");
    CHECK(lines[4] == "Team Season Length: 3");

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

TEST_CASE("season-simulator nfl preset seeded run is deterministic and includes tie outcomes", "[acceptance][nfl]") {
    const auto samplePath = (std::filesystem::path(PROJECT_SOURCE_DIR) / "sample_input.txt").string();

    auto r1 = runProcess(SEASON_SIMULATOR_EXE_PATH, {samplePath, "500", "--preset", "nfl", "--seed", "2026"});
    auto r2 = runProcess(SEASON_SIMULATOR_EXE_PATH, {samplePath, "500", "--preset", "nfl", "--seed", "2026"});
    REQUIRE(r1.exitCode == 0);
    REQUIRE(r2.exitCode == 0);
    CHECK(stripTimingLine(r1.out) == stripTimingLine(r2.out));
    CHECK(r1.out.find("-1,") != std::string::npos);
}
