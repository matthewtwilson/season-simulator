#include <catch2/catch_test_macros.hpp>

#include <common/simulator.h>
#include "../test_helpers.h"

#include <filesystem>
#include <fstream>
#include <numeric>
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

TEST_CASE("base executable prints usage on missing arguments", "[acceptance][base]") {
    auto res = runProcess(BASE_EXE_PATH, {});
    CHECK(res.exitCode == 0);
    CHECK(res.err.find("usage:") != std::string::npos);
    CHECK(res.out.empty());
}

TEST_CASE("base executable produces exact output for deterministic completed season", "[acceptance][base]") {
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
    auto res = runProcess(BASE_EXE_PATH, {tf.string(), "5"});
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

TEST_CASE("base executable runs sample_input.txt with valid record bucket totals", "[acceptance][base]") {
    const auto samplePath = (std::filesystem::path(PROJECT_SOURCE_DIR) / "sample_input.txt").string();
    const int runs = 100;
    auto res = runProcess(BASE_EXE_PATH, {samplePath, std::to_string(runs)});
    REQUIRE(res.exitCode == 0);

    auto lines = splitLines(res.out);
    REQUIRE(lines.size() >= 20);
    CHECK(lines[0] == "PPG: 46.75");
    CHECK(lines[1] == "Total League Games: 12");
    CHECK(lines[2] == "League Games Played: 4");
    CHECK(lines[3] == "Teams: 8");
    CHECK(lines[4] == "Team Season Length: 3");
    CHECK(lines[5] == "Team Name,PFPG,PAPG");

    // Locate the record distribution table header ("Team,...")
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

TEST_CASE("base simulator seeded run on sample_input.txt is reproducible", "[acceptance][base]") {
    const auto samplePath = (std::filesystem::path(PROJECT_SOURCE_DIR) / "sample_input.txt");

    auto runOnce = [&]() {
        std::ifstream f(samplePath);
        REQUIRE(f.is_open());
        SIMULATOR::simulator sim(f);
        sim.seed(2026u);
        return captureStreams([&]() { sim.processAndRun(200); });
    };

    auto r1 = runOnce();
    auto r2 = runOnce();
    CHECK(r1.out == r2.out);
    CHECK(r1.out.find("Total League Games: 12") != std::string::npos);
    CHECK(r1.out.find("Team,0-3,1-2,2-1,3-0,") != std::string::npos);
}
