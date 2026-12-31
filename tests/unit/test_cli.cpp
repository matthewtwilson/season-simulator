#include <catch2/catch_test_macros.hpp>

#include <common/cli.h>
#include <stdexcept>
#include <string>
#include <vector>

using namespace SIMULATOR;

namespace {

CliOptions parse(std::vector<std::string> args) {
    std::vector<char*> argv;
    argv.reserve(args.size());
    for (auto& a : args) {
        argv.push_back(a.data());
    }
    return parseCliArgs(static_cast<int>(argv.size()), argv.data());
}

} // namespace

TEST_CASE("parseCliArgs handles nominal and optional flags", "[unit][cli]") {
    SECTION("Positional arguments only") {
        auto opts = parse({"season-simulator", "schedule.txt", "1000"});
        CHECK(opts.scheduleFile == "schedule.txt");
        CHECK(opts.runs == 1000);
        CHECK_FALSE(opts.preset.has_value());
        CHECK_FALSE(opts.configFile.has_value());
        CHECK_FALSE(opts.seed.has_value());
        CHECK(opts.threads == 1);
        CHECK(opts.format == "csv");
        CHECK_FALSE(opts.outputFile.has_value());
        CHECK_FALSE(opts.showHelp);
    }

    SECTION("All optional flags in mixed positions") {
        auto opts = parse({
            "season-simulator",
            "--preset", "nhl",
            "nhl.txt",
            "--config", "override.cfg",
            "500",
            "--seed", "42",
            "--threads", "4",
            "--format", "JSON",
            "--output", "out.json"
        });
        CHECK(opts.scheduleFile == "nhl.txt");
        CHECK(opts.runs == 500);
        REQUIRE(opts.preset.has_value());
        CHECK(*opts.preset == "nhl");
        REQUIRE(opts.configFile.has_value());
        CHECK(*opts.configFile == "override.cfg");
        REQUIRE(opts.seed.has_value());
        CHECK(*opts.seed == 42u);
        CHECK(opts.threads == 4u);
        CHECK(opts.format == "json");
        REQUIRE(opts.outputFile.has_value());
        CHECK(*opts.outputFile == "out.json");

        auto overrides = opts.buildOverrideLines();
        REQUIRE(overrides.size() == 4);
        CHECK(overrides[0] == "preset=nhl");
        CHECK(overrides[1] == "config=override.cfg");
        CHECK(overrides[2] == "output_format=json");
        CHECK(overrides[3] == "threads=4");
    }

    SECTION("Help flag returns immediately") {
        auto opts = parse({"season-simulator", "--help"});
        CHECK(opts.showHelp);
    }
}

TEST_CASE("parseCliArgs rejects invalid arguments and values", "[unit][cli]") {
    CHECK_THROWS_AS(parse({"season-simulator"}), std::invalid_argument);
    CHECK_THROWS_AS(parse({"season-simulator", "only_one.txt"}), std::invalid_argument);
    CHECK_THROWS_AS(parse({"season-simulator", "a.txt", "10", "extra"}), std::invalid_argument);
    CHECK_THROWS_AS(parse({"season-simulator", "a.txt", "0"}), std::invalid_argument);
    CHECK_THROWS_AS(parse({"season-simulator", "a.txt", "-5"}), std::invalid_argument);
    CHECK_THROWS_AS(parse({"season-simulator", "a.txt", "abc"}), std::invalid_argument);
    CHECK_THROWS_AS(parse({"season-simulator", "a.txt", "10", "--unknown"}), std::invalid_argument);
    CHECK_THROWS_AS(parse({"season-simulator", "a.txt", "10", "--seed"}), std::invalid_argument);
    CHECK_THROWS_AS(parse({"season-simulator", "a.txt", "10", "--threads", "0"}), std::invalid_argument);
    CHECK_THROWS_AS(parse({"season-simulator", "a.txt", "10", "--format", "xml"}), std::invalid_argument);
}
