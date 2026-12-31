#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "../test_helpers.h"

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

std::string normalizeNewlines(const std::string& text) {
    auto lines = splitLines(text);
    std::ostringstream oss;
    for (const auto& l : lines) {
        if (l.rfind("Ran in ", 0) == 0) continue;
        oss << l << "\n";
    }
    return oss.str();
}

} // namespace

TEST_CASE("season-simulator runs multi-conference NFL-style playoffs with byes, reseeding, and neutral final", "[acceptance][playoffs]") {
    const std::string schedule =
        "Settings\n"
        "preset=nfl\n"
        "playoffs_enabled=true\n"
        "playoff_qualifiers_per_division=1\n"
        "playoff_wildcards=1\n"
        "playoff_reseed=true\n"
        "playoff_series_lengths=1,1,1\n"
        "playoff_neutral_final=true\n"
        "final_fallback=alphabetical\n"
        "\n"
        "Conferences\n"
        "AFC\n"
        "NFC\n"
        "\n"
        "Divisions\n"
        "AFC,AFC East\n"
        "AFC,AFC North\n"
        "NFC,NFC East\n"
        "NFC,NFC North\n"
        "\n"
        "Teams\n"
        "AFC East,Bills\n"
        "AFC East,Dolphins\n"
        "AFC North,Ravens\n"
        "AFC North,Bengals\n"
        "NFC East,Eagles\n"
        "NFC East,Cowboys\n"
        "NFC North,Lions\n"
        "NFC North,Packers\n"
        "\n"
        "Season\n"
        "Dolphins,Bills,10,31\n"
        "Bengals,Ravens,17,24\n"
        "Ravens,Bills,14,28\n"
        "Bengals,Dolphins,10,21\n"
        "Cowboys,Eagles,13,27\n"
        "Packers,Lions,20,24\n"
        "Lions,Eagles,17,30\n"
        "Packers,Cowboys,10,20\n";

    // Completed regular season:
    // AFC: Bills (2-0, Seed 1 -> BYE!), Ravens (1-1, Seed 2, AFC North winner), Dolphins (1-1, Seed 3 WC), Bengals (0-2, out)
    // NFC: Eagles (2-0, Seed 1 -> BYE!), Lions (1-1, Seed 2, NFC North winner), Cowboys (1-1, Seed 3 WC), Packers (0-2, out)
    TempFile tf(schedule, "nfl_playoffs_");
    auto r1 = runProcess(SEASON_SIMULATOR_EXE_PATH, {tf.string(), "200", "--seed", "2026"});
    auto r2 = runProcess(SEASON_SIMULATOR_EXE_PATH, {tf.string(), "200", "--seed", "2026"});
    REQUIRE(r1.exitCode == 0);
    REQUIRE(r2.exitCode == 0);

    const std::string out = normalizeNewlines(r1.out);
    CHECK(out == normalizeNewlines(r2.out));

    CHECK(out.find("Playoff Seeding (AFC)\nTeam,MadePlayoffs,Seed1,Seed2,Seed3,\n") != std::string::npos);
    CHECK(out.find("Playoff Seeding (NFC)\nTeam,MadePlayoffs,Seed1,Seed2,Seed3,\n") != std::string::npos);
    CHECK(out.find("Bills,100.0%,100.0%,0.0%,0.0%,\n") != std::string::npos);
    CHECK(out.find("Eagles,100.0%,100.0%,0.0%,0.0%,\n") != std::string::npos);
    CHECK(out.find("Bengals,0.0%,0.0%,0.0%,0.0%,\n") != std::string::npos);
    CHECK(out.find("Packers,0.0%,0.0%,0.0%,0.0%,\n") != std::string::npos);

    // Check Playoff Odds header and championship total == ~100%
    CHECK(out.find("Playoff Odds\nTeam,MadePlayoffs,ConfFinals,Finals,Champion,\n") != std::string::npos);

    auto lines = splitLines(out);
    size_t oddsIdx = 0;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (lines[i] == "Playoff Odds") {
            oddsIdx = i + 2;
            break;
        }
    }
    REQUIRE(oddsIdx > 0);
    double champSum = 0.0;
    for (size_t i = oddsIdx; i < oddsIdx + 8 && i < lines.size(); ++i) {
        auto cells = splitCsv(lines[i]);
        REQUIRE(cells.size() >= 5);
        std::string champStr = cells[4];
        REQUIRE(!champStr.empty());
        REQUIRE(champStr.back() == '%');
        champStr.pop_back();
        champSum += std::stod(champStr);
        // Bills & Eagles got Round 1 BYE so ConfFinals (cells[2]) must be 100.0%
        if (cells[0] == "Bills" || cells[0] == "Eagles") {
            CHECK(cells[2] == "100.0%");
        }
    }
    CHECK(champSum == Catch::Approx(100.0).margin(0.4));
}

TEST_CASE("season-simulator respects partially played Postseason games in NHL best-of-7 series", "[acceptance][playoffs]") {
    const std::string schedule =
        "Settings\n"
        "preset=nhl\n"
        "playoffs_enabled=true\n"
        "playoff_qualifiers_per_division=0\n"
        "playoff_teams=4\n"
        "playoff_series_lengths=7,7\n"
        "playoff_home_pattern=2-2-1-1-1\n"
        "final_fallback=alphabetical\n"
        "\n"
        "Teams\n"
        "Bruins\n"
        "Rangers\n"
        "Panthers\n"
        "Leafs\n"
        "\n"
        "Season\n"
        "Leafs,Bruins,1,4\n"
        "Panthers,Bruins,1,3\n"
        "Rangers,Bruins,1,2\n"
        "Leafs,Rangers,1,3\n"
        "Panthers,Rangers,1,2\n"
        "Leafs,Panthers,1,2\n"
        "\n"
        "Postseason\n"
        "Bruins,Leafs,1,4\n"
        "Bruins,Leafs,1,3\n"
        "Leafs,Bruins,4,2\n"
        "Leafs,Bruins,3,1\n";

    // Seeds: 1=Bruins (6 pts), 2=Rangers (4 pts), 3=Panthers (2 pts), 4=Leafs (0 pts).
    // Round 1: Bruins (1) vs Leafs (4), Rangers (2) vs Panthers (3).
    // In Postseason, Leafs ALREADY swept Bruins 4-0 -> Leafs MUST reach Finals 100.0%, Bruins 0.0%!
    TempFile tf(schedule, "nhl_mid_playoffs_");
    auto res = runProcess(SEASON_SIMULATOR_EXE_PATH, {tf.string(), "50", "--seed", "77"});
    REQUIRE(res.exitCode == 0);

    const std::string out = normalizeNewlines(res.out);
    auto lines = splitLines(out);
    size_t oddsIdx = 0;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (lines[i] == "Playoff Odds") {
            oddsIdx = i + 2;
            break;
        }
    }
    REQUIRE(oddsIdx > 0);
    for (size_t i = oddsIdx; i < oddsIdx + 4 && i < lines.size(); ++i) {
        auto cells = splitCsv(lines[i]);
        REQUIRE(cells.size() >= 4);
        if (cells[0] == "Leafs") {
            CHECK(cells[2] == "100.0%"); // Finals == 100%
        } else if (cells[0] == "Bruins") {
            CHECK(cells[2] == "0.0%");   // Eliminated in Round 1
            CHECK(cells[3] == "0.0%");   // Champion == 0%
        }
    }
}
