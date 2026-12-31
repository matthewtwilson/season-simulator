#include "../config.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace SIMULATOR {

namespace {

std::vector<std::string> splitTokenList(const std::string& value, char delim = ',') {
    std::vector<std::string> out;
    std::istringstream is(value);
    std::string item;
    while (std::getline(is, item, delim)) {
        auto trimmed = trimString(item);
        if (!trimmed.empty()) {
            out.push_back(trimmed);
        }
    }
    return out;
}

bool parseBool(const std::string& token) {
    auto v = toLowerString(trimString(token));
    if (v == "true" || v == "1" || v == "yes" || v == "on") return true;
    if (v == "false" || v == "0" || v == "no" || v == "off") return false;
    throw std::invalid_argument("Invalid boolean value: " + token);
}

double parseDouble(const std::string& token) {
    std::size_t idx = 0;
    double val = std::stod(token, &idx);
    if (idx != token.size()) {
        throw std::invalid_argument("Invalid numeric value: " + token);
    }
    return val;
}

unsigned int parseUint(const std::string& token) {
    auto trimmed = trimString(token);
    if (trimmed.empty() || trimmed[0] == '-') {
        throw std::invalid_argument("Invalid unsigned integer value: " + token);
    }
    std::size_t idx = 0;
    unsigned long val = std::stoul(trimmed, &idx);
    if (idx != trimmed.size()) {
        throw std::invalid_argument("Invalid unsigned integer value: " + token);
    }
    return static_cast<unsigned int>(val);
}

TieResolutionStage parseTieStage(const std::string& value) {
    // Format: name,home_win,away_win,continue,winner_outcome,loser_outcome[,counts_goals=true|false][,strength_scaled=true|false]
    auto tokens = splitTokenList(value, ',');
    if (tokens.size() < 6) {
        throw std::invalid_argument("tie_stage requires at least 6 comma-separated fields: " + value);
    }

    TieResolutionStage stage;
    stage.name = tokens[0];
    stage.homeWinWeight = parseDouble(tokens[1]);
    stage.awayWinWeight = parseDouble(tokens[2]);
    stage.continueWeight = parseDouble(tokens[3]);
    if (stage.homeWinWeight < 0.0 || stage.awayWinWeight < 0.0 || stage.continueWeight < 0.0) {
        throw std::invalid_argument("tie_stage weights must be non-negative: " + value);
    }
    if (stage.homeWinWeight + stage.awayWinWeight + stage.continueWeight <= 0.0) {
        throw std::invalid_argument("tie_stage weights must sum to > 0: " + value);
    }
    stage.winnerOutcome = parseOutcome(tokens[4]);
    stage.loserOutcome = parseOutcome(tokens[5]);

    for (std::size_t i = 6; i < tokens.size(); ++i) {
        auto eq = tokens[i].find('=');
        if (eq == std::string::npos) {
            throw std::invalid_argument("Invalid optional tie_stage attribute (expected key=value): " + tokens[i]);
        }
        auto k = toLowerString(trimString(tokens[i].substr(0, eq)));
        auto v = trimString(tokens[i].substr(eq + 1));
        if (k == "counts_goals" || k == "counts_toward_goals") {
            stage.countsTowardGoals = parseBool(v);
        } else if (k == "strength_scaled") {
            stage.strengthScaled = parseBool(v);
        } else {
            throw std::invalid_argument("Unknown tie_stage attribute: " + k);
        }
    }

    return stage;
}

void setIndexedTieStage(std::vector<TieResolutionStage>& stages, const std::string& indexStr, const std::string& value) {
    unsigned int oneBased = parseUint(indexStr);
    if (oneBased == 0) {
        throw std::invalid_argument("tie_stage index must be >= 1");
    }
    std::size_t idx = static_cast<std::size_t>(oneBased - 1);
    if (idx >= stages.size()) {
        stages.resize(idx + 1);
    }
    stages[idx] = parseTieStage(value);
}

} // namespace

std::string trimString(const std::string& s) {
    std::size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
        ++start;
    }
    std::size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
        --end;
    }
    return s.substr(start, end - start);
}

std::string toLowerString(const std::string& s) {
    std::string res = s;
    std::transform(res.begin(), res.end(), res.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return res;
}

std::string expandHomePattern(const std::string& rawPattern) {
    std::string trimmed = trimString(rawPattern);
    if (trimmed.empty()) {
        throw std::invalid_argument("Empty playoff home pattern");
    }

    // Check if dash-separated counts like "2-2-1-1-1" or "2-3-2"
    if (trimmed.find('-') != std::string::npos || std::isdigit(static_cast<unsigned char>(trimmed[0]))) {
        auto parts = splitTokenList(trimmed, '-');
        if (parts.empty()) {
            throw std::invalid_argument("Invalid playoff home pattern: " + rawPattern);
        }
        std::string expanded;
        bool isHomeBlock = true;
        for (const auto& p : parts) {
            unsigned int count = parseUint(p);
            if (count == 0) {
                throw std::invalid_argument("Playoff home pattern block count must be >= 1: " + rawPattern);
            }
            expanded.append(count, isHomeBlock ? 'H' : 'A');
            isHomeBlock = !isHomeBlock;
        }
        return expanded;
    }

    // Otherwise explicit sequence of H / A / N characters
    std::string result;
    result.reserve(trimmed.size());
    for (char ch : trimmed) {
        char up = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        if (up != 'H' && up != 'A' && up != 'N') {
            throw std::invalid_argument("Invalid character in playoff home pattern (expected H, A, or N): " + rawPattern);
        }
        result.push_back(up);
    }
    return result;
}

unsigned int PlayoffConfig::bestOfForRound(std::size_t roundIdx) const {
    if (seriesLengths.empty()) return 1u;
    if (roundIdx < seriesLengths.size()) return seriesLengths[roundIdx];
    return seriesLengths.back();
}

std::string PlayoffConfig::homePatternForRound(std::size_t roundIdx, unsigned int bestOf, bool isFinalRound) const {
    if (isFinalRound && neutralFinal) {
        return std::string(std::max(1u, bestOf), 'N');
    }

    std::string pat;
    if (roundIdx < roundHomePatterns.size() && !roundHomePatterns[roundIdx].empty()) {
        pat = roundHomePatterns[roundIdx];
    } else if (!defaultHomePattern.empty() && defaultHomePattern.size() >= bestOf) {
        pat = defaultHomePattern.substr(0, bestOf);
    } else {
        if (bestOf <= 1) pat = "H";
        else if (bestOf == 3) pat = "HAH";
        else if (bestOf == 5) pat = "HHAAH";
        else if (bestOf == 7) pat = "HHAAHAH";
        else {
            pat.reserve(bestOf);
            for (unsigned int i = 0; i < bestOf; ++i) {
                pat.push_back((i % 2 == 0) ? 'H' : 'A');
            }
        }
    }

    // Extend or trim to match bestOf games
    while (pat.size() < bestOf) {
        pat.push_back(pat.back());
    }
    if (pat.size() > bestOf) {
        pat.resize(bestOf);
    }
    return pat;
}

Outcome parseOutcome(const std::string& token) {
    auto v = toLowerString(trimString(token));
    if (v == "reg_win" || v == "win" || v == "w") return Outcome::RegWin;
    if (v == "reg_loss" || v == "loss" || v == "l") return Outcome::RegLoss;
    if (v == "tie" || v == "draw" || v == "t") return Outcome::Tie;
    if (v == "ot_win" || v == "otw") return Outcome::OtWin;
    if (v == "ot_loss" || v == "otl") return Outcome::OtLoss;
    if (v == "so_win" || v == "sow") return Outcome::SoWin;
    if (v == "so_loss" || v == "sol") return Outcome::SoLoss;
    throw std::invalid_argument("Unknown outcome type: " + token);
}

TiebreakerRule parseTiebreakerRule(const std::string& token) {
    auto v = toLowerString(trimString(token));
    if (v == "points_pct" || v == "pts_pct") return TiebreakerRule::PointsPct;
    if (v == "regulation_wins" || v == "rw") return TiebreakerRule::RegulationWins;
    if (v == "regulation_and_ot_wins" || v == "row") return TiebreakerRule::RegulationAndOtWins;
    if (v == "total_wins" || v == "wins" || v == "w") return TiebreakerRule::TotalWins;
    if (v == "head_to_head" || v == "h2h") return TiebreakerRule::HeadToHead;
    if (v == "head_to_head_nhl" || v == "h2h_nhl") return TiebreakerRule::HeadToHeadNhl;
    if (v == "division_win_pct" || v == "div_pct") return TiebreakerRule::DivisionWinPct;
    if (v == "common_games_win_pct" || v == "common_pct") return TiebreakerRule::CommonGamesWinPct;
    if (v == "common_games_win_pct_min4" || v == "common_pct_min4") return TiebreakerRule::CommonGamesWinPctMin4;
    if (v == "conference_win_pct" || v == "conf_pct") return TiebreakerRule::ConferenceWinPct;
    if (v == "strength_of_victory" || v == "sov") return TiebreakerRule::StrengthOfVictory;
    if (v == "strength_of_schedule" || v == "sos") return TiebreakerRule::StrengthOfSchedule;
    if (v == "combined_pf_pa_conf_rank" || v == "conf_pf_pa_rank") return TiebreakerRule::CombinedPfPaConfRank;
    if (v == "combined_pf_pa_league_rank" || v == "league_pf_pa_rank") return TiebreakerRule::CombinedPfPaLeagueRank;
    if (v == "net_points_common") return TiebreakerRule::NetPointsCommon;
    if (v == "net_points_conference" || v == "net_points_conf") return TiebreakerRule::NetPointsConference;
    if (v == "net_points" || v == "point_diff" || v == "pd") return TiebreakerRule::NetPoints;
    if (v == "net_touchdowns" || v == "net_td" || v == "td_diff") return TiebreakerRule::NetTouchdowns;
    if (v == "goal_diff" || v == "gd") return TiebreakerRule::GoalDiff;
    if (v == "goals_for" || v == "gf" || v == "points_for" || v == "pf") return TiebreakerRule::GoalsFor;
    if (v == "goals_against" || v == "ga" || v == "points_against" || v == "pa" || v == "fewest_points_allowed") {
        return TiebreakerRule::GoalsAgainst;
    }
    if (v == "shutouts" || v == "so") return TiebreakerRule::Shutouts;
    if (v == "gd_plus_shutouts") return TiebreakerRule::GdPlusShutouts;
    throw std::invalid_argument("Unknown tiebreaker rule: " + token);
}

unsigned int LeagueConfig::maxPointsPerGame() const {
    unsigned int best = 0;
    for (auto p : outcomePoints) {
        if (p > best) best = p;
    }
    return best;
}

LeagueConfig LeagueConfig::makePreset(const std::string& name) {
    auto key = toLowerString(trimString(name));
    LeagueConfig cfg;

    if (key == "base" || key == "default" || key == "winloss") {
        cfg.presetName = "base";
        cfg.outcomePoints = {1, 0, 0, 0, 0, 0, 0};
        cfg.recordLabelFormat = RecordLabelFormat::WinLoss;
        cfg.primaryKey = StandingsPrimaryKey::Points;
        cfg.extraGameColumns = ExtraGameColumns::None;
        cfg.simModel = SimModel::FixedWeights;
        cfg.fixedWeights = {0.5, 0.5};
        cfg.outputRecordBuckets = true;
        cfg.outputPositionBuckets = false;
        cfg.finalFallback = FinalFallback::Alphabetical;
        return cfg;
    }

    if (key == "nfl") {
        cfg.presetName = "nfl";
        cfg.outcomePoints = {2, 0, 1, 0, 0, 0, 0};
        cfg.recordLabelFormat = RecordLabelFormat::WinLossTie;
        cfg.primaryKey = StandingsPrimaryKey::Points;
        cfg.extraGameColumns = ExtraGameColumns::Touchdowns;
        cfg.simModel = SimModel::FixedWeights;
        cfg.fixedWeights = {0.49, 0.49, 0.02};
        cfg.pythagoreanExponent = 2.37;
        cfg.normalStdDev = 10.5;
        cfg.deriveTouchdownsFromPoints = true;
        cfg.tiebreakers = {
            TiebreakerRule::HeadToHead,
            TiebreakerRule::DivisionWinPct,
            TiebreakerRule::CommonGamesWinPct,
            TiebreakerRule::ConferenceWinPct,
            TiebreakerRule::StrengthOfVictory,
            TiebreakerRule::StrengthOfSchedule,
            TiebreakerRule::CombinedPfPaConfRank,
            TiebreakerRule::CombinedPfPaLeagueRank,
            TiebreakerRule::NetPointsCommon,
            TiebreakerRule::NetPoints,
            TiebreakerRule::NetTouchdowns
        };
        cfg.wildcardTiebreakers = {
            TiebreakerRule::HeadToHead,
            TiebreakerRule::ConferenceWinPct,
            TiebreakerRule::CommonGamesWinPctMin4,
            TiebreakerRule::StrengthOfVictory,
            TiebreakerRule::StrengthOfSchedule,
            TiebreakerRule::CombinedPfPaConfRank,
            TiebreakerRule::CombinedPfPaLeagueRank,
            TiebreakerRule::NetPointsConference,
            TiebreakerRule::NetPoints,
            TiebreakerRule::NetTouchdowns
        };
        cfg.playoffTieStages = {
            {"overtime", 0.50, 0.50, 0.00, Outcome::OtWin, Outcome::OtLoss, true, false}
        };
        cfg.playoffs.enabled = false;
        cfg.playoffs.qualifiersPerDivision = 1;
        cfg.playoffs.wildcardsPerConference = 3;
        cfg.playoffs.divisionWinnersTopSeeds = true;
        cfg.playoffs.reseedEachRound = true;
        cfg.playoffs.seriesLengths = {1, 1, 1, 1};
        cfg.playoffs.neutralFinal = true;
        cfg.outputRecordBuckets = true;
        cfg.outputPositionBuckets = false;
        cfg.multiTeamMode = MultiTeamTieMode::NflEliminateAndRestart;
        cfg.finalFallback = FinalFallback::CoinFlip;
        return cfg;
    }

    if (key == "clubsoccer" || key == "soccer") {
        cfg.presetName = "clubsoccer";
        cfg.outcomePoints = {3, 0, 1, 0, 0, 0, 0};
        cfg.recordLabelFormat = RecordLabelFormat::Points;
        cfg.primaryKey = StandingsPrimaryKey::Points;
        cfg.extraGameColumns = ExtraGameColumns::None;
        cfg.simModel = SimModel::Poisson;
        cfg.homeAdvantage = 1.0;
        cfg.tiebreakers = {
            TiebreakerRule::HeadToHead,
            TiebreakerRule::GoalDiff,
            TiebreakerRule::GoalsFor,
            TiebreakerRule::TotalWins,
            TiebreakerRule::GdPlusShutouts
        };
        cfg.multiTeamMode = MultiTeamTieMode::Simultaneous;
        cfg.twoTeamOnlyH2h = true;
        cfg.finalFallback = FinalFallback::Alphabetical;
        cfg.outputRecordBuckets = true;
        cfg.outputPositionBuckets = true;
        return cfg;
    }

    if (key == "nhl" || key == "hockey") {
        cfg.presetName = "nhl";
        cfg.outcomePoints = {2, 0, 0, 2, 1, 2, 1};
        cfg.recordLabelFormat = RecordLabelFormat::Points;
        cfg.primaryKey = StandingsPrimaryKey::Points;
        cfg.extraGameColumns = ExtraGameColumns::Finish;
        cfg.simModel = SimModel::Poisson;
        cfg.homeAdvantage = 1.0;
        cfg.tieStages = {
            {"overtime", 0.40, 0.40, 0.20, Outcome::OtWin, Outcome::OtLoss, true, false},
            {"shootout", 0.50, 0.50, 0.00, Outcome::SoWin, Outcome::SoLoss, false, false}
        };
        cfg.playoffTieStages = {
            {"overtime", 0.50, 0.50, 0.00, Outcome::OtWin, Outcome::OtLoss, true, false}
        };
        cfg.playoffs.enabled = false;
        cfg.playoffs.qualifiersPerDivision = 3;
        cfg.playoffs.wildcardsPerConference = 2;
        cfg.playoffs.divisionWinnersTopSeeds = true;
        cfg.playoffs.reseedEachRound = false;
        cfg.playoffs.seriesLengths = {7, 7, 7, 7};
        cfg.playoffs.defaultHomePattern = "HHAAHAH";
        cfg.playoffs.neutralFinal = false;
        cfg.tiebreakers = {
            TiebreakerRule::PointsPct,
            TiebreakerRule::RegulationWins,
            TiebreakerRule::RegulationAndOtWins,
            TiebreakerRule::TotalWins,
            TiebreakerRule::HeadToHeadNhl,
            TiebreakerRule::GoalDiff,
            TiebreakerRule::GoalsFor
        };
        cfg.multiTeamMode = MultiTeamTieMode::Simultaneous;
        cfg.twoTeamOnlyH2h = false;
        cfg.finalFallback = FinalFallback::CoinFlip;
        cfg.outputRecordBuckets = true;
        cfg.outputPositionBuckets = true;
        return cfg;
    }

    throw std::invalid_argument("Unknown league preset: " + name);
}

void LeagueConfig::applySettingLine(const std::string& rawLine, const std::string& baseDir) {
    // Strip inline comments starting with '#'
    std::string line = rawLine;
    auto hashPos = line.find('#');
    if (hashPos != std::string::npos) {
        line = line.substr(0, hashPos);
    }
    line = trimString(line);
    if (line.empty()) {
        return;
    }

    auto eqPos = line.find('=');
    if (eqPos == std::string::npos) {
        throw std::invalid_argument("Invalid setting line (expected key=value): " + rawLine);
    }

    const std::string key = toLowerString(trimString(line.substr(0, eqPos)));
    const std::string value = trimString(line.substr(eqPos + 1));

    if (key == "preset") {
        *this = makePreset(value);
        return;
    }

    if (key == "config") {
        std::filesystem::path p(value);
        if (p.is_relative() && !baseDir.empty()) {
            p = std::filesystem::path(baseDir) / p;
        }
        applySettingsFile(p.string());
        return;
    }

    if (key == "sim_model" || key == "simulation") {
        auto v = toLowerString(value);
        if (v == "fixed" || v == "fixed_weights") simModel = SimModel::FixedWeights;
        else if (v == "poisson") simModel = SimModel::Poisson;
        else if (v == "pythagorean") simModel = SimModel::Pythagorean;
        else if (v == "normal") simModel = SimModel::Normal;
        else throw std::invalid_argument("Unknown sim_model: " + value);
        return;
    }

    if (key == "fixed_weights") {
        auto tokens = splitTokenList(value, ',');
        if (tokens.size() != 2 && tokens.size() != 3) {
            throw std::invalid_argument("fixed_weights must have 2 (home,away) or 3 (home,away,tie) weights: " + value);
        }
        std::vector<double> w;
        double sum = 0.0;
        for (const auto& t : tokens) {
            double d = parseDouble(t);
            if (d < 0.0) throw std::invalid_argument("fixed_weights must be non-negative: " + value);
            w.push_back(d);
            sum += d;
        }
        if (sum <= 0.0) throw std::invalid_argument("fixed_weights must sum to > 0: " + value);
        fixedWeights = std::move(w);
        return;
    }

    if (key == "home_advantage") {
        double v = parseDouble(value);
        if (v <= 0.0) throw std::invalid_argument("home_advantage must be > 0: " + value);
        homeAdvantage = v;
        return;
    }

    if (key == "pythagorean_exponent") {
        double v = parseDouble(value);
        if (v <= 0.0) throw std::invalid_argument("pythagorean_exponent must be > 0: " + value);
        pythagoreanExponent = v;
        return;
    }

    if (key == "normal_stddev") {
        double v = parseDouble(value);
        if (v <= 0.0) throw std::invalid_argument("normal_stddev must be > 0: " + value);
        normalStdDev = v;
        return;
    }

    if (key == "derive_touchdowns" || key == "derive_touchdowns_from_points") {
        deriveTouchdownsFromPoints = parseBool(value);
        return;
    }

    if (key == "preseason_weight") {
        double v = parseDouble(value);
        if (v < 0.0) throw std::invalid_argument("preseason_weight must be >= 0: " + value);
        preseasonWeight = v;
        return;
    }

    if (key == "record_labels" || key == "record_label_format") {
        auto v = toLowerString(value);
        if (v == "win_loss" || v == "wl") recordLabelFormat = RecordLabelFormat::WinLoss;
        else if (v == "win_loss_tie" || v == "wlt") recordLabelFormat = RecordLabelFormat::WinLossTie;
        else if (v == "points" || v == "pts") recordLabelFormat = RecordLabelFormat::Points;
        else throw std::invalid_argument("Unknown record_labels format: " + value);
        return;
    }

    if (key == "primary_key" || key == "standings_primary_key") {
        auto v = toLowerString(value);
        if (v == "points" || v == "pts") primaryKey = StandingsPrimaryKey::Points;
        else if (v == "points_pct" || v == "pts_pct" || v == "win_pct") primaryKey = StandingsPrimaryKey::PointsPct;
        else throw std::invalid_argument("Unknown primary_key: " + value);
        return;
    }

    if (key == "extra_game_columns") {
        auto v = toLowerString(value);
        if (v == "none") extraGameColumns = ExtraGameColumns::None;
        else if (v == "finish") extraGameColumns = ExtraGameColumns::Finish;
        else if (v == "touchdowns" || v == "td") extraGameColumns = ExtraGameColumns::Touchdowns;
        else throw std::invalid_argument("Unknown extra_game_columns: " + value);
        return;
    }

    if (key.rfind("points.", 0) == 0) {
        auto outcomeToken = key.substr(7);
        Outcome out = parseOutcome(outcomeToken);
        outcomePoints[static_cast<std::size_t>(out)] = parseUint(value);
        return;
    }

    if (key == "tie_stages" && toLowerString(value) == "none") {
        tieStages.clear();
        return;
    }

    if (key.rfind("tie_stage.", 0) == 0) {
        setIndexedTieStage(tieStages, key.substr(10), value);
        return;
    }

    if (key == "playoff_tie_stages" && toLowerString(value) == "none") {
        playoffTieStages.clear();
        return;
    }

    if (key.rfind("playoff_tie_stage.", 0) == 0) {
        setIndexedTieStage(playoffTieStages, key.substr(18), value);
        return;
    }

    if (key == "tiebreakers") {
        tiebreakers.clear();
        if (toLowerString(value) != "none" && !value.empty()) {
            for (const auto& tok : splitTokenList(value, ',')) {
                tiebreakers.push_back(parseTiebreakerRule(tok));
            }
        }
        return;
    }

    if (key == "wildcard_tiebreakers") {
        wildcardTiebreakers.clear();
        if (toLowerString(value) != "none" && !value.empty()) {
            for (const auto& tok : splitTokenList(value, ',')) {
                wildcardTiebreakers.push_back(parseTiebreakerRule(tok));
            }
        }
        return;
    }

    if (key == "multi_team_tie_mode") {
        auto v = toLowerString(value);
        if (v == "simultaneous") multiTeamMode = MultiTeamTieMode::Simultaneous;
        else if (v == "nfl" || v == "nfl_eliminate_and_restart") multiTeamMode = MultiTeamTieMode::NflEliminateAndRestart;
        else throw std::invalid_argument("Unknown multi_team_tie_mode: " + value);
        return;
    }

    if (key == "two_team_only_h2h") {
        twoTeamOnlyH2h = parseBool(value);
        return;
    }

    if (key == "final_fallback" || key == "tiebreak_fallback") {
        auto v = toLowerString(value);
        if (v == "coin_flip" || v == "random") finalFallback = FinalFallback::CoinFlip;
        else if (v == "alphabetical" || v == "alpha") finalFallback = FinalFallback::Alphabetical;
        else throw std::invalid_argument("Unknown final_fallback: " + value);
        return;
    }

    if (key == "output_record_buckets") {
        outputRecordBuckets = parseBool(value);
        return;
    }

    if (key == "output_position_buckets") {
        outputPositionBuckets = parseBool(value);
        return;
    }

    if (key == "output_playoff_odds") {
        outputPlayoffOdds = parseBool(value);
        return;
    }

    if (key == "playoffs_enabled" || key == "playoffs") {
        playoffs.enabled = parseBool(value);
        if (playoffs.enabled) outputPlayoffOdds = true;
        return;
    }

    if (key == "playoff_qualifiers_per_division" || key == "playoff_div_qualifiers") {
        playoffs.qualifiersPerDivision = parseUint(value);
        if (playoffs.qualifiersPerDivision > 0) {
            playoffs.enabled = true;
            outputPlayoffOdds = true;
        }
        return;
    }

    if (key == "playoff_wildcards" || key == "playoff_wildcards_per_conference") {
        playoffs.wildcardsPerConference = parseUint(value);
        if (playoffs.wildcardsPerConference > 0) {
            playoffs.enabled = true;
            outputPlayoffOdds = true;
        }
        return;
    }

    if (key == "playoff_teams" || key == "playoff_teams_per_conference") {
        playoffs.totalQualifiersPerConference = parseUint(value);
        if (playoffs.totalQualifiersPerConference > 0) {
            playoffs.enabled = true;
            outputPlayoffOdds = true;
        }
        return;
    }

    if (key == "playoff_div_winners_top_seeds") {
        playoffs.divisionWinnersTopSeeds = parseBool(value);
        return;
    }

    if (key == "playoff_reseed" || key == "playoff_reseed_each_round") {
        playoffs.reseedEachRound = parseBool(value);
        return;
    }

    if (key == "playoff_series_lengths") {
        playoffs.seriesLengths.clear();
        for (const auto& tok : splitTokenList(value, ',')) {
            unsigned int n = parseUint(tok);
            if (n == 0 || (n % 2 == 0)) {
                throw std::invalid_argument("playoff_series_lengths entries must be odd integers >= 1: " + value);
            }
            playoffs.seriesLengths.push_back(n);
        }
        if (playoffs.seriesLengths.empty()) {
            throw std::invalid_argument("playoff_series_lengths cannot be empty");
        }
        return;
    }

    if (key == "playoff_home_pattern") {
        playoffs.defaultHomePattern = expandHomePattern(value);
        return;
    }

    if (key.rfind("playoff_home_pattern.", 0) == 0) {
        unsigned int oneBased = parseUint(key.substr(21));
        if (oneBased == 0) {
            throw std::invalid_argument("playoff_home_pattern round index must be >= 1");
        }
        std::size_t idx = static_cast<std::size_t>(oneBased - 1);
        if (idx >= playoffs.roundHomePatterns.size()) {
            playoffs.roundHomePatterns.resize(idx + 1);
        }
        playoffs.roundHomePatterns[idx] = expandHomePattern(value);
        return;
    }

    if (key == "playoff_neutral_final") {
        playoffs.neutralFinal = parseBool(value);
        return;
    }

    if (key == "output_format" || key == "format") {
        auto v = toLowerString(value);
        if (v == "csv") outputFormat = OutputFormat::Csv;
        else if (v == "json") outputFormat = OutputFormat::Json;
        else throw std::invalid_argument("Unknown output_format: " + value);
        return;
    }

    if (key == "threads") {
        unsigned int n = parseUint(value);
        if (n == 0) {
            throw std::invalid_argument("threads must be >= 1");
        }
        threads = n;
        return;
    }

    throw std::invalid_argument("Unknown setting key: " + key);
}

void LeagueConfig::applySettingsStream(std::istream& in, const std::string& baseDir) {
    std::string line;
    while (std::getline(in, line)) {
        applySettingLine(line, baseDir);
    }
}

void LeagueConfig::applySettingsFile(const std::string& filePath) {
    std::ifstream in(filePath);
    if (!in.is_open()) {
        throw std::runtime_error("Failed to open config file: " + filePath);
    }
    std::filesystem::path p(filePath);
    applySettingsStream(in, p.parent_path().string());
}

} // namespace SIMULATOR
