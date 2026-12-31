#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <common/config.h>
#include "../test_helpers.h"

#include <sstream>
#include <stdexcept>

using namespace SIMULATOR;
using test_support::TempFile;

TEST_CASE("LeagueConfig presets initialize expected league rules", "[unit][config]") {
    SECTION("base preset") {
        auto cfg = LeagueConfig::makePreset("base");
        CHECK(cfg.presetName == "base");
        CHECK(cfg.outcomePoints[static_cast<std::size_t>(Outcome::RegWin)] == 1);
        CHECK(cfg.outcomePoints[static_cast<std::size_t>(Outcome::Tie)] == 0);
        CHECK(cfg.recordLabelFormat == RecordLabelFormat::WinLoss);
        CHECK(cfg.simModel == SimModel::FixedWeights);
        CHECK(cfg.fixedWeights == std::vector<double>{0.5, 0.5});
        CHECK(cfg.outputPositionBuckets == false);
    }

    SECTION("nfl preset") {
        auto cfg = LeagueConfig::makePreset("NFL");
        CHECK(cfg.presetName == "nfl");
        CHECK(cfg.outcomePoints[static_cast<std::size_t>(Outcome::RegWin)] == 2);
        CHECK(cfg.outcomePoints[static_cast<std::size_t>(Outcome::Tie)] == 1);
        CHECK(cfg.recordLabelFormat == RecordLabelFormat::WinLossTie);
        CHECK(cfg.extraGameColumns == ExtraGameColumns::Touchdowns);
        CHECK(cfg.fixedWeights == std::vector<double>{0.49, 0.49, 0.02});
        CHECK(cfg.multiTeamMode == MultiTeamTieMode::NflEliminateAndRestart);
        CHECK(cfg.finalFallback == FinalFallback::CoinFlip);
    }

    SECTION("clubsoccer preset") {
        auto cfg = LeagueConfig::makePreset("soccer");
        CHECK(cfg.presetName == "clubsoccer");
        CHECK(cfg.outcomePoints[static_cast<std::size_t>(Outcome::RegWin)] == 3);
        CHECK(cfg.outcomePoints[static_cast<std::size_t>(Outcome::Tie)] == 1);
        CHECK(cfg.recordLabelFormat == RecordLabelFormat::Points);
        CHECK(cfg.simModel == SimModel::Poisson);
        CHECK(cfg.tieStages.empty());
        CHECK(cfg.twoTeamOnlyH2h == true);
        CHECK(cfg.finalFallback == FinalFallback::Alphabetical);
        CHECK(cfg.outputPositionBuckets == true);
        REQUIRE(cfg.tiebreakers.size() == 5);
        CHECK(cfg.tiebreakers[0] == TiebreakerRule::HeadToHead);
        CHECK(cfg.tiebreakers[4] == TiebreakerRule::GdPlusShutouts);
    }

    SECTION("nhl preset") {
        auto cfg = LeagueConfig::makePreset("nhl");
        CHECK(cfg.presetName == "nhl");
        CHECK(cfg.outcomePoints[static_cast<std::size_t>(Outcome::RegWin)] == 2);
        CHECK(cfg.outcomePoints[static_cast<std::size_t>(Outcome::OtWin)] == 2);
        CHECK(cfg.outcomePoints[static_cast<std::size_t>(Outcome::SoWin)] == 2);
        CHECK(cfg.outcomePoints[static_cast<std::size_t>(Outcome::OtLoss)] == 1);
        CHECK(cfg.outcomePoints[static_cast<std::size_t>(Outcome::SoLoss)] == 1);
        CHECK(cfg.extraGameColumns == ExtraGameColumns::Finish);
        CHECK(cfg.simModel == SimModel::Poisson);
        REQUIRE(cfg.tieStages.size() == 2);
        CHECK(cfg.tieStages[0].name == "overtime");
        CHECK(cfg.tieStages[0].homeWinWeight == Catch::Approx(0.40));
        CHECK(cfg.tieStages[0].awayWinWeight == Catch::Approx(0.40));
        CHECK(cfg.tieStages[0].continueWeight == Catch::Approx(0.20));
        CHECK(cfg.tieStages[0].countsTowardGoals == true);
        CHECK(cfg.tieStages[1].name == "shootout");
        CHECK(cfg.tieStages[1].countsTowardGoals == false);
    }

    SECTION("unknown preset throws") {
        CHECK_THROWS_AS(LeagueConfig::makePreset("quidditch"), std::invalid_argument);
    }
}

TEST_CASE("LeagueConfig parses key=value lines, comments, stages, and external files", "[unit][config]") {
    SECTION("Valid multi-line stream with comments and overrides") {
        std::istringstream ss(
            "# NHL custom config\n"
            "preset = nhl\n"
            "home_advantage = 1.08 # slight home ice boost\n"
            "tie_stage.1 = overtime, 0.42, 0.38, 0.20, OT_WIN, OT_LOSS, counts_goals=true, strength_scaled=true\n"
            "tie_stage.2 = shootout, 0.52, 0.48, 0.00, SO_WIN, SO_LOSS, counts_goals=false\n"
            "tiebreakers = rw, row, total_wins, gd, gf\n"
            "final_fallback = alphabetical\n"
            "output_record_buckets = true\n"
            "output_position_buckets = false\n"
        );
        LeagueConfig cfg;
        cfg.applySettingsStream(ss);

        CHECK(cfg.presetName == "nhl");
        CHECK(cfg.homeAdvantage == Catch::Approx(1.08));
        REQUIRE(cfg.tieStages.size() == 2);
        CHECK(cfg.tieStages[0].homeWinWeight == Catch::Approx(0.42));
        CHECK(cfg.tieStages[0].awayWinWeight == Catch::Approx(0.38));
        CHECK(cfg.tieStages[0].strengthScaled == true);
        CHECK(cfg.tieStages[1].homeWinWeight == Catch::Approx(0.52));
        CHECK(cfg.tieStages[1].countsTowardGoals == false);
        CHECK(cfg.finalFallback == FinalFallback::Alphabetical);
        CHECK(cfg.outputPositionBuckets == false);
        REQUIRE(cfg.tiebreakers.size() == 5);
        CHECK(cfg.tiebreakers[0] == TiebreakerRule::RegulationWins);

        CHECK(parseTiebreakerRule("points_against") == TiebreakerRule::GoalsAgainst);
        CHECK(parseTiebreakerRule("pa") == TiebreakerRule::GoalsAgainst);
        CHECK(parseTiebreakerRule("goals_against") == TiebreakerRule::GoalsAgainst);
        CHECK(parseTiebreakerRule("ga") == TiebreakerRule::GoalsAgainst);
        CHECK(parseTiebreakerRule("fewest_points_allowed") == TiebreakerRule::GoalsAgainst);
    }

    SECTION("External config file loaded via config= directive") {
        TempFile extCfg(
            "preset=clubsoccer\n"
            "home_advantage=1.15\n"
            "points.reg_win=4\n",
            "ext_cfg_"
        );

        LeagueConfig cfg;
        cfg.applySettingLine("config=" + extCfg.string());
        CHECK(cfg.presetName == "clubsoccer");
        CHECK(cfg.homeAdvantage == Catch::Approx(1.15));
        CHECK(cfg.outcomePoints[static_cast<std::size_t>(Outcome::RegWin)] == 4);
    }

    SECTION("Invalid setting lines throw std::invalid_argument") {
        LeagueConfig cfg;
        CHECK_THROWS_AS(cfg.applySettingLine("missing_equals_sign"), std::invalid_argument);
        CHECK_THROWS_AS(cfg.applySettingLine("unknown_key=123"), std::invalid_argument);
        CHECK_THROWS_AS(cfg.applySettingLine("sim_model=magic"), std::invalid_argument);
        CHECK_THROWS_AS(cfg.applySettingLine("fixed_weights=1.0"), std::invalid_argument);
        CHECK_THROWS_AS(cfg.applySettingLine("fixed_weights=-0.5,1.5"), std::invalid_argument);
        CHECK_THROWS_AS(cfg.applySettingLine("fixed_weights=0,0"), std::invalid_argument);
        CHECK_THROWS_AS(cfg.applySettingLine("home_advantage=0"), std::invalid_argument);
        CHECK_THROWS_AS(cfg.applySettingLine("tie_stage.0=ot,0.5,0.5,0,OT_WIN,OT_LOSS"), std::invalid_argument);
        CHECK_THROWS_AS(cfg.applySettingLine("tie_stage.1=ot,0.5,0.5"), std::invalid_argument);
        CHECK_THROWS_AS(cfg.applySettingLine("tie_stage.1=ot,0,0,0,OT_WIN,OT_LOSS"), std::invalid_argument);
        CHECK_THROWS_AS(cfg.applySettingLine("tiebreakers=made_up_rule"), std::invalid_argument);
        CHECK_THROWS_AS(cfg.applySettingLine("points.invalid=2"), std::invalid_argument);
        CHECK_THROWS_AS(cfg.applySettingLine("points.reg_win=-1"), std::invalid_argument);
        CHECK_THROWS_AS(cfg.applySettingsFile("nonexistent_config_file_xyz.cfg"), std::runtime_error);
        CHECK_THROWS_AS(cfg.applySettingLine("playoff_series_lengths=2,4"), std::invalid_argument);
        CHECK_THROWS_AS(cfg.applySettingLine("playoff_home_pattern.0=H"), std::invalid_argument);
        CHECK_THROWS_AS(cfg.applySettingLine("playoff_home_pattern=XYZ"), std::invalid_argument);
        CHECK_THROWS_AS(cfg.applySettingLine("threads=0"), std::invalid_argument);
        CHECK_THROWS_AS(cfg.applySettingLine("threads=-2"), std::invalid_argument);
    }

    SECTION("Threads and output_format keys parse cleanly") {
        LeagueConfig cfg;
        cfg.applySettingLine("threads=4");
        cfg.applySettingLine("output_format=json");
        CHECK(cfg.threads == 4u);
        CHECK(cfg.outputFormat == OutputFormat::Json);
    }

    SECTION("Playoff configuration keys parse cleanly") {
        std::istringstream ss(
            "preset=nfl\n"
            "playoffs_enabled=true\n"
            "playoff_qualifiers_per_division=1\n"
            "playoff_wildcards=3\n"
            "playoff_reseed=true\n"
            "playoff_series_lengths=1,1,1,1\n"
            "playoff_home_pattern=2-2-1-1-1\n"
            "playoff_home_pattern.1=H\n"
            "playoff_neutral_final=true\n"
        );
        LeagueConfig cfg;
        cfg.applySettingsStream(ss);
        CHECK(cfg.playoffs.enabled == true);
        CHECK(cfg.outputPlayoffOdds == true);
        CHECK(cfg.playoffs.qualifiersPerDivision == 1);
        CHECK(cfg.playoffs.wildcardsPerConference == 3);
        CHECK(cfg.playoffs.reseedEachRound == true);
        CHECK(cfg.playoffs.seriesLengths == std::vector<unsigned int>{1, 1, 1, 1});
        CHECK(cfg.playoffs.defaultHomePattern == "HHAAHAH");
        CHECK(cfg.playoffs.roundHomePatterns[0] == "H");
        CHECK(cfg.playoffs.neutralFinal == true);
    }
}
