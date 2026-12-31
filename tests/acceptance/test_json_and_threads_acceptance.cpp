#include <catch2/catch_test_macros.hpp>

#include "../test_helpers.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using test_support::TempFile;
using test_support::runProcess;

namespace {

std::string trimWhitespace(const std::string& s) {
    std::size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    std::size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

// Lightweight structural JSON balance validator (strings, braces, brackets, no trailing commas)
bool isStructurallyBalancedJson(const std::string& text) {
    std::string trimmed = trimWhitespace(text);
    if (trimmed.size() < 2 || trimmed.front() != '{' || trimmed.back() != '}') return false;

    std::string stack;
    bool inString = false;
    bool escaped = false;
    char lastNonSpace = '\0';

    for (char c : trimmed) {
        if (inString) {
            if (escaped) {
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == '"') {
                inString = false;
                lastNonSpace = '"';
            }
            continue;
        }

        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;

        if (c == '"') {
            inString = true;
            continue;
        }
        if (c == '{' || c == '[') {
            stack.push_back(c);
        } else if (c == '}' || c == ']') {
            if (stack.empty()) return false;
            if (lastNonSpace == ',') return false; // trailing comma invalid in RFC 8259
            char expected = (c == '}') ? '{' : '[';
            if (stack.back() != expected) return false;
            stack.pop_back();
        }
        lastNonSpace = c;
    }

    return !inString && stack.empty();
}

} // namespace

TEST_CASE("season-simulator --format json --threads 4 emits pure deterministic JSON", "[acceptance][json][threads]") {
    const std::string schedule =
        "Settings\n"
        "preset=nfl\n"
        "sim_model=normal\n"
        "output_position_buckets=true\n"
        "playoffs_enabled=true\n"
        "playoff_qualifiers_per_division=1\n"
        "playoff_wildcards=1\n"
        "playoff_series_lengths=1,1,1\n"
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
        "Dolphins,Bills,10,28,1,4\n"
        "Bengals,Ravens,17,24,2,3\n"
        "Cowboys,Eagles,14,27,2,3\n"
        "Packers,Lions,20,24,2,3\n"
        "Bills,Ravens\n"
        "Dolphins,Bengals\n"
        "Eagles,Lions\n"
        "Cowboys,Packers\n";

    TempFile tf(schedule, "json_threads_");

    auto r1 = runProcess(SEASON_SIMULATOR_EXE_PATH, {
        tf.string(), "250", "--format", "json", "--threads", "4", "--seed", "2026"
    });
    auto r2 = runProcess(SEASON_SIMULATOR_EXE_PATH, {
        tf.string(), "250", "--format", "json", "--threads", "4", "--seed", "2026"
    });

    REQUIRE(r1.exitCode == 0);
    REQUIRE(r2.exitCode == 0);
    CHECK(r1.out == r2.out);
    CHECK(isStructurallyBalancedJson(r1.out));

    // Timing line must go to stderr, NOT pollute JSON stdout
    CHECK(r1.out.find("Ran in ") == std::string::npos);
    CHECK(r1.err.find("Ran in ") != std::string::npos);

    // Key structured fields present
    CHECK(r1.out.find("\"preset\": \"nfl\"") != std::string::npos);
    CHECK(r1.out.find("\"runs\": 250") != std::string::npos);
    CHECK(r1.out.find("\"threads\": 4") != std::string::npos);
    CHECK(r1.out.find("\"conferences\": [") != std::string::npos);
    CHECK(r1.out.find("\"divisions\": [") != std::string::npos);
    CHECK(r1.out.find("\"record_buckets\": {") != std::string::npos);
    CHECK(r1.out.find("\"position_scope\": \"division\"") != std::string::npos);
    CHECK(r1.out.find("\"position_pcts\": [") != std::string::npos);
    CHECK(r1.out.find("\"playoffs\": {") != std::string::npos);
    CHECK(r1.out.find("\"made_playoffs_pct\":") != std::string::npos);
    CHECK(r1.out.find("\"seed_pcts\": {") != std::string::npos);
    CHECK(r1.out.find("\"round_pcts\": {") != std::string::npos);
    CHECK(r1.out.find("\"champion_pct\":") != std::string::npos);
}

TEST_CASE("season-simulator --format json --output writes clean JSON file with multi-threading", "[acceptance][json][threads]") {
    const auto samplePath = (std::filesystem::path(PROJECT_SOURCE_DIR) / "sample_clubsoccer.txt").string();
    TempFile outFile("", "soccer_json_out_");

    auto res = runProcess(SEASON_SIMULATOR_EXE_PATH, {
        samplePath, "200", "--preset", "clubsoccer", "--format", "json",
        "--threads", "4", "--seed", "99", "--output", outFile.string()
    });
    REQUIRE(res.exitCode == 0);
    CHECK(res.out.empty());

    std::ifstream in(outFile.path());
    std::ostringstream ss;
    ss << in.rdbuf();
    const std::string content = ss.str();

    CHECK(isStructurallyBalancedJson(content));
    CHECK(content.find("\"preset\": \"clubsoccer\"") != std::string::npos);
    CHECK(content.find("\"runs\": 200") != std::string::npos);
    CHECK(content.find("\"threads\": 4") != std::string::npos);
    CHECK(content.find("\"Arsenal\"") != std::string::npos);
    CHECK(content.find("\"position_scope\": \"league\"") != std::string::npos);
}
