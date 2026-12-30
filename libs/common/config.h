#pragma once

#include <array>
#include <cstddef>
#include <istream>
#include <string>
#include <vector>

namespace SIMULATOR {

enum class Outcome : std::size_t {
    RegWin = 0,
    RegLoss = 1,
    Tie = 2,
    OtWin = 3,
    OtLoss = 4,
    SoWin = 5,
    SoLoss = 6,
    Count = 7
};

constexpr std::size_t kOutcomeCount = static_cast<std::size_t>(Outcome::Count);

enum class FinishType {
    Regulation,
    Overtime,
    Shootout
};

enum class RecordLabelFormat {
    WinLoss,
    WinLossTie,
    Points
};

enum class StandingsPrimaryKey {
    Points,
    PointsPct
};

enum class ExtraGameColumns {
    None,
    Finish,
    Touchdowns
};

enum class SimModel {
    FixedWeights,
    Poisson,
    Pythagorean,
    Normal
};

enum class TiebreakerRule {
    PointsPct,
    RegulationWins,
    RegulationAndOtWins,
    TotalWins,
    HeadToHead,
    HeadToHeadNhl,
    DivisionWinPct,
    CommonGamesWinPct,
    CommonGamesWinPctMin4,
    ConferenceWinPct,
    StrengthOfVictory,
    StrengthOfSchedule,
    CombinedPfPaConfRank,
    CombinedPfPaLeagueRank,
    NetPointsCommon,
    NetPointsConference,
    NetPoints,
    NetTouchdowns,
    GoalDiff,
    GoalsFor,
    Shutouts,
    GdPlusShutouts
};

enum class MultiTeamTieMode {
    Simultaneous,
    NflEliminateAndRestart
};

enum class FinalFallback {
    CoinFlip,
    Alphabetical
};

enum class OutputFormat {
    Csv,
    Json
};

struct TieResolutionStage {
    std::string name;
    double homeWinWeight = 0.5;
    double awayWinWeight = 0.5;
    double continueWeight = 0.0;
    Outcome winnerOutcome = Outcome::OtWin;
    Outcome loserOutcome = Outcome::OtLoss;
    bool countsTowardGoals = true;
    bool strengthScaled = false;
};

struct LeagueConfig {
    std::string presetName = "base";

    // Outcome points & standings buckets
    std::array<unsigned int, kOutcomeCount> outcomePoints = {1, 0, 0, 0, 0, 0, 0};
    RecordLabelFormat recordLabelFormat = RecordLabelFormat::WinLoss;
    StandingsPrimaryKey primaryKey = StandingsPrimaryKey::Points;

    // Input format & priors
    ExtraGameColumns extraGameColumns = ExtraGameColumns::None;
    double preseasonWeight = 0.0;

    // Regulation simulation model
    SimModel simModel = SimModel::FixedWeights;
    std::vector<double> fixedWeights = {0.5, 0.5};
    double homeAdvantage = 1.0;
    double pythagoreanExponent = 2.37;
    double normalStdDev = 10.5;
    bool deriveTouchdownsFromPoints = false;

    // Ordered tie-resolution stages when regulation ends tied
    std::vector<TieResolutionStage> tieStages;
    std::vector<TieResolutionStage> playoffTieStages;

    // Tiebreaker configuration
    std::vector<TiebreakerRule> tiebreakers;
    std::vector<TiebreakerRule> wildcardTiebreakers;
    MultiTeamTieMode multiTeamMode = MultiTeamTieMode::Simultaneous;
    bool twoTeamOnlyH2h = false;
    FinalFallback finalFallback = FinalFallback::Alphabetical;

    // Output configuration
    bool outputRecordBuckets = true;
    bool outputPositionBuckets = false;
    bool outputPlayoffOdds = false;
    OutputFormat outputFormat = OutputFormat::Csv;

    unsigned int maxPointsPerGame() const;
    static LeagueConfig makePreset(const std::string& name);
    void applySettingLine(const std::string& line, const std::string& baseDir = "");
    void applySettingsStream(std::istream& in, const std::string& baseDir = "");
    void applySettingsFile(const std::string& filePath);
};

std::string trimString(const std::string& s);
std::string toLowerString(const std::string& s);
Outcome parseOutcome(const std::string& token);
TiebreakerRule parseTiebreakerRule(const std::string& token);

} // namespace SIMULATOR
