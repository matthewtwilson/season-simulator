#include "../simulator.h"
#include "../conference.h"
#include "../division.h"
#include "../game.h"
#include "../playoffs.h"
#include "../team.h"
#include "../tiebreaker.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <unordered_map>

namespace SIMULATOR {

namespace {

std::vector<std::string> splitCsvTokens(const std::string& line) {
    std::vector<std::string> tokens;
    std::istringstream is(line);
    std::string token;
    while (std::getline(is, token, ',')) {
        tokens.push_back(trimString(token));
    }
    return tokens;
}

bool parseUnsignedInt(const std::string& s, unsigned int& out) {
    if (s.empty() || s[0] == '-') return false;
    try {
        std::size_t idx = 0;
        unsigned long val = std::stoul(s, &idx);
        if (idx != s.size()) return false;
        out = static_cast<unsigned int>(val);
        return true;
    } catch (...) {
        return false;
    }
}

FinishType parseFinishToken(const std::string& token) {
    auto v = toLowerString(trimString(token));
    if (v.empty() || v == "reg" || v == "regulation") return FinishType::Regulation;
    if (v == "ot" || v == "overtime") return FinishType::Overtime;
    if (v == "so" || v == "shootout") return FinishType::Shootout;
    throw std::invalid_argument("Unknown game finish type: " + token);
}

bool isNeutralToken(const std::string& token) {
    auto v = toLowerString(trimString(token));
    return v == "n" || v == "neutral";
}

bool spansMultipleDivisions(std::vector<team*>::const_iterator first,
                            std::vector<team*>::const_iterator last) {
    const division* firstDiv = nullptr;
    for (auto it = first; it != last; ++it) {
        if (!*it || !(*it)->getDivision()) continue;
        if (!firstDiv) {
            firstDiv = (*it)->getDivision();
        } else if ((*it)->getDivision() != firstDiv) {
            return true;
        }
    }
    return false;
}

std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 2);
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
        case '"':  out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                out += buf;
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    out.push_back('"');
    return out;
}

} // namespace

simulator::simulator(std::istream& infile)
    : simulator(infile, LeagueConfig::makePreset("base"), {}, "")
{
}

simulator::simulator(std::istream& infile,
                     LeagueConfig initialConfig,
                     std::vector<std::string> overrides,
                     std::string baseDir)
    : points(0)
    , preseasonPoints(0)
    , preseasonGamesCount(0)
    , totalRuns(0)
    , gen(std::random_device{}())
    , config(std::move(initialConfig))
    , file(infile)
    , cliOverrideLines(std::move(overrides))
    , scheduleBaseDir(std::move(baseDir))
    , cliOverridesApplied(false)
    , seasonLengthCached(0)
{
}

simulator::~simulator() = default;

void simulator::seed(unsigned int s) {
    gen.seed(s);
}

void simulator::setThreads(unsigned int numThreads) {
    config.threads = std::max(1u, numThreads);
}

unsigned int simulator::getThreads() const {
    return config.threads;
}

const LeagueConfig& simulator::getConfig() const {
    return config;
}

void simulator::effectiveTeamStats(const team* t, double& effPf, double& effPa, double& effGp) const {
    if (!t) {
        effPf = 0.0;
        effPa = 0.0;
        effGp = 0.0;
        return;
    }
    const double w = config.preseasonWeight;
    effPf = static_cast<double>(t->getPointsFor()) + w * static_cast<double>(t->getPreseasonPointsFor());
    effPa = static_cast<double>(t->getPointsAgainst()) + w * static_cast<double>(t->getPreseasonPointsAgainst());
    effGp = static_cast<double>(t->getGamesPlayed()) + w * static_cast<double>(t->getPreseasonGamesPlayed());
}

double simulator::effectiveLeaguePpg() const {
    const double w = config.preseasonWeight;
    const double totalPts = static_cast<double>(points) + w * static_cast<double>(preseasonPoints);
    const double totalGames = static_cast<double>(playedGames.size()) + w * static_cast<double>(preseasonGamesCount);
    return (totalGames > 0.0) ? (totalPts / totalGames) : 0.0;
}

double simulator::computeTeamStrength(const team* t) const {
    if (!t) return 0.5;
    if (t->getManualRating().has_value()) {
        return std::clamp(*t->getManualRating(), 0.01, 0.99);
    }

    double pf = 0.0;
    double pa = 0.0;
    double gp = 0.0;
    effectiveTeamStats(t, pf, pa, gp);
    if (gp <= 0.0) {
        return 0.5;
    }

    if (pf <= 0.0 && pa <= 0.0) return 0.5;
    if (pa <= 0.0) return 0.95;
    if (pf <= 0.0) return 0.05;

    const double expVal = config.pythagoreanExponent;
    const double pfPow = std::pow(pf, expVal);
    const double paPow = std::pow(pa, expVal);
    const double denom = pfPow + paPow;
    if (denom <= 0.0) return 0.5;
    return std::clamp(pfPow / denom, 0.01, 0.99);
}

double simulator::computeLog5WinProb(double pHome, double pAway, double oddsBias) {
    const double h = std::clamp(pHome, 0.001, 0.999);
    const double a = std::clamp(pAway, 0.001, 0.999);
    const double bias = (oddsBias > 0.0) ? oddsBias : 1.0;
    const double num = bias * h * (1.0 - a);
    const double den = num + a * (1.0 - h);
    if (den <= 0.0) return 0.5;
    return std::clamp(num / den, 0.001, 0.999);
}

void simulator::processAndRun(unsigned long long runs) {
    processFile();
    runSimulation(runs);
}

team* simulator::createTeam(const std::string& inName) {
    auto ptr = std::make_unique<team>(inName, static_cast<unsigned int>(kOutcomeCount));
    team* raw = ptr.get();
    teamStorage.push_back(std::move(ptr));
    teams.push_back(raw);
    return raw;
}

division* simulator::createDivision(const std::string& inName) {
    auto ptr = std::make_unique<division>(inName, this);
    division* raw = ptr.get();
    divisions.push_back(std::move(ptr));
    return raw;
}

conference* simulator::createConference(const std::string& inName) {
    auto ptr = std::make_unique<conference>(inName);
    conference* raw = ptr.get();
    conferences.push_back(std::move(ptr));
    return raw;
}

void simulator::applyCliOverridesOnce() {
    if (cliOverridesApplied) return;
    cliOverridesApplied = true;
    for (const auto& line : cliOverrideLines) {
        config.applySettingLine(line, "");
    }
}

void simulator::initializeRecordLabels(unsigned int seasonLength) {
    recordLabels.clear();

    switch (config.recordLabelFormat) {
    case RecordLabelFormat::WinLoss: {
        for (unsigned int i = 0; i <= seasonLength; ++i) {
            std::stringstream label;
            label << i << "-" << (seasonLength - i);
            recordLabels.emplace_back(true, label.str());
        }
        break;
    }
    case RecordLabelFormat::WinLossTie: {
        for (unsigned int i = 0; i < seasonLength; ++i) {
            std::stringstream label;
            label << i << "-" << (seasonLength - i);
            recordLabels.emplace_back(true, label.str());
            label.str("");
            label.clear();
            label << i << "-" << (seasonLength - i - 1) << "-1";
            recordLabels.emplace_back(true, label.str());
        }
        std::stringstream lastLabel;
        lastLabel << seasonLength << "-0";
        recordLabels.emplace_back(true, lastLabel.str());
        break;
    }
    case RecordLabelFormat::Points: {
        const unsigned int maxPts = seasonLength * std::max(1u, config.maxPointsPerGame());
        for (unsigned int i = 0; i <= maxPts; ++i) {
            recordLabels.emplace_back(true, std::to_string(i));
        }
        break;
    }
    }
}

unsigned int simulator::calculateRecordBucketFromResults(const std::vector<unsigned int>& real,
                                                         const std::vector<unsigned int>& proj) const {
    unsigned int total = 0;
    const std::size_t n = std::min({real.size(), proj.size(), kOutcomeCount});
    for (std::size_t i = 0; i < n; ++i) {
        total += (real[i] + proj[i]) * config.outcomePoints[i];
    }
    return total;
}

unsigned int simulator::getTeamTotalPoints(const team* t) const {
    return calculateRecordBucketFromResults(t->getResults(), t->getProjectedResults());
}

double simulator::getTeamPointsPct(const team* t) const {
    const unsigned int gp = t->getGamesPlayed() + t->getProjectedGamesPlayed();
    const unsigned int maxPpg = std::max(1u, config.maxPointsPerGame());
    if (gp == 0) return 0.0;
    return static_cast<double>(getTeamTotalPoints(t)) / static_cast<double>(gp * maxPpg);
}

double simulator::calculatePrimarySortKey(const team* t) const {
    if (config.primaryKey == StandingsPrimaryKey::PointsPct) {
        return getTeamPointsPct(t);
    }
    return static_cast<double>(getTeamTotalPoints(t));
}

void simulator::processFile() {
    enum class stage { init, settings, conferencelist, divisionlist, teamlist, preseason, season, postseason };

    stage currStage = stage::init;

    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const std::string trimmed = trimString(line);

        if (trimmed == "Settings") {
            currStage = stage::settings;
        } else if (trimmed == "Conferences") {
            applyCliOverridesOnce();
            currStage = stage::conferencelist;
        } else if (trimmed == "Divisions") {
            applyCliOverridesOnce();
            currStage = stage::divisionlist;
        } else if (trimmed == "Teams") {
            applyCliOverridesOnce();
            currStage = stage::teamlist;
        } else if (trimmed == "Preseason") {
            applyCliOverridesOnce();
            currStage = stage::preseason;
        } else if (trimmed == "Season") {
            applyCliOverridesOnce();
            currStage = stage::season;
        } else if (trimmed == "Postseason") {
            applyCliOverridesOnce();
            currStage = stage::postseason;
        } else {
            switch (currStage) {
            case stage::settings:
                processSetting(line);
                break;
            case stage::conferencelist:
                processConference(trimmed);
                break;
            case stage::divisionlist:
                processDivision(trimmed);
                break;
            case stage::teamlist:
                processTeam(trimmed);
                break;
            case stage::preseason:
                processPreseasonGame(trimmed);
                break;
            case stage::season:
                processRegularSeasonGame(trimmed);
                break;
            case stage::postseason:
                processPostseasonGame(trimmed);
                break;
            default:
                break;
            }
        }
    }

    applyCliOverridesOnce();
}

void simulator::processSetting(const std::string& line) {
    config.applySettingLine(line, scheduleBaseDir);
}

void simulator::runSimulation(unsigned long long runs) {
    const double ppg = playedGames.empty()
        ? 0.0
        : static_cast<double>(points) / static_cast<double>(playedGames.size());

    unsigned int seasonLength = 0;
    if (!teams.empty()) {
        seasonLength = static_cast<unsigned int>(
            ((2 * (playedGames.size() + futureGames.size())) + teams.size() - 1) / teams.size());
    }
    seasonLengthCached = seasonLength;

    if (config.outputFormat == OutputFormat::Csv) {
        std::cout << "PPG: " << ppg << std::endl;
        std::cout << "Total League Games: " << playedGames.size() + futureGames.size() << std::endl;
        std::cout << "League Games Played: " << playedGames.size() << std::endl;
        std::cout << "Teams: " << teams.size() << std::endl;
        std::cout << "Team Season Length: " << seasonLength << std::endl;

        std::cout << "Team Name,PFPG,PAPG" << std::endl;
        for (const auto* t : teams) {
            std::cout
                << t->getName()
                << ","
                << static_cast<double>(t->getPointsFor()) / std::max(1u, t->getGamesPlayed())
                << ","
                << static_cast<double>(t->getPointsAgainst()) / std::max(1u, t->getGamesPlayed())
                << std::endl;
        }
    }

    initializeRecordLabels(seasonLength);
    for (auto* t : teams) {
        t->initializeRecordBuckets(static_cast<unsigned int>(recordLabels.size()));
    }

    for (auto& g : futureGames) {
        precalculateProbability(g.get());
    }

    simulateFutureGames(runs);
    output();
}

void simulator::processConference(const std::string& line) {
    if (!line.empty()) {
        createConference(line);
    }
}

void simulator::processDivision(const std::string& line) {
    if (line.empty()) return;

    if (line.find(',') == std::string::npos) {
        createDivision(line);
    } else {
        auto tokens = splitCsvTokens(line);
        if (tokens.size() >= 2) {
            division* div = createDivision(tokens[1]);
            conference* conf = getConference(tokens[0]);
            if (conf) {
                conf->addDivision(div);
            } else {
                std::cerr << "Invalid conference: " << tokens[0] << std::endl;
            }
        }
    }
}

void simulator::processTeam(const std::string& line) {
    if (line.empty()) return;

    auto tokens = splitCsvTokens(line);
    if (tokens.empty()) return;

    std::optional<double> rating;
    if (tokens.size() >= 2) {
        const auto lowerLast = toLowerString(tokens.back());
        if (lowerLast.rfind("rating=", 0) == 0) {
            rating = std::stod(tokens.back().substr(7));
            tokens.pop_back();
        }
    }

    team* created = nullptr;
    if (tokens.size() == 1) {
        created = createTeam(tokens[0]);
    } else if (tokens.size() >= 2) {
        created = createTeam(tokens[1]);
        division* div = getDivision(tokens[0]);
        if (div) {
            div->addTeam(created);
        } else {
            std::cerr << "Invalid division: " << tokens[0] << std::endl;
        }
    }

    if (created && rating.has_value()) {
        created->setManualRating(*rating);
    }
}

void simulator::processPreseasonGame(const std::string& line) {
    if (line.empty()) return;

    auto tokens = splitCsvTokens(line);
    if (tokens.size() < 4) return;

    if (isNeutralToken(tokens.back())) {
        tokens.pop_back();
    }
    if (tokens.size() < 4) return;

    team* awayTeam = getTeam(tokens[0]);
    team* homeTeam = getTeam(tokens[1]);
    if (!homeTeam || !awayTeam) {
        std::cerr << "One or more invalid team in Preseason: " << line << std::endl;
        return;
    }

    unsigned int awayPts = 0;
    unsigned int homePts = 0;
    if (!parseUnsignedInt(tokens[2], awayPts) || !parseUnsignedInt(tokens[3], homePts)) {
        std::cerr << "Invalid scores in Preseason game line: " << line << std::endl;
        return;
    }

    preseasonPoints += homePts + awayPts;
    ++preseasonGamesCount;
    homeTeam->addPreseasonGame(homePts, awayPts);
    awayTeam->addPreseasonGame(awayPts, homePts);
}

void simulator::processRegularSeasonGame(const std::string& line) {
    if (line.empty()) return;

    auto tokens = splitCsvTokens(line);
    if (tokens.size() < 2) return;

    bool neutral = false;
    if (tokens.size() >= 3 && isNeutralToken(tokens.back())) {
        neutral = true;
        tokens.pop_back();
    }

    team* awayTeam = getTeam(tokens[0]);
    team* homeTeam = getTeam(tokens[1]);
    if (!homeTeam || !awayTeam) {
        std::cerr << "One or more invalid team: " << line << std::endl;
        return;
    }

    if (tokens.size() >= 4) {
        unsigned int awayPts = 0;
        unsigned int homePts = 0;
        if (!parseUnsignedInt(tokens[2], awayPts) || !parseUnsignedInt(tokens[3], homePts)) {
            std::cerr << "Invalid scores in game line: " << line << std::endl;
            return;
        }

        auto g = std::make_unique<game>(homeTeam, awayTeam, homePts, awayPts, false);
        g->setPlayed(true);
        g->setNeutralSite(neutral);

        FinishType finish = FinishType::Regulation;
        if (config.extraGameColumns == ExtraGameColumns::Finish && tokens.size() >= 5) {
            finish = parseFinishToken(tokens[4]);
            g->setFinishType(finish);
        } else if (config.extraGameColumns == ExtraGameColumns::Touchdowns && tokens.size() >= 6) {
            unsigned int awayTd = 0;
            unsigned int homeTd = 0;
            if (parseUnsignedInt(tokens[4], awayTd) && parseUnsignedInt(tokens[5], homeTd)) {
                g->setTouchdowns(homeTd, awayTd);
                homeTeam->addTouchdowns(homeTd, awayTd);
                awayTeam->addTouchdowns(awayTd, homeTd);
            } else {
                std::cerr << "Invalid touchdowns in game line: " << line << std::endl;
            }
        }

        points += homePts + awayPts;
        homeTeam->addGame(homePts, awayPts);
        awayTeam->addGame(awayPts, homePts);

        Outcome homeOut = Outcome::Tie;
        Outcome awayOut = Outcome::Tie;
        if (homePts > awayPts) {
            if (finish == FinishType::Overtime) {
                homeOut = Outcome::OtWin;
                awayOut = Outcome::OtLoss;
            } else if (finish == FinishType::Shootout) {
                homeOut = Outcome::SoWin;
                awayOut = Outcome::SoLoss;
            } else {
                homeOut = Outcome::RegWin;
                awayOut = Outcome::RegLoss;
            }
        } else if (awayPts > homePts) {
            if (finish == FinishType::Overtime) {
                homeOut = Outcome::OtLoss;
                awayOut = Outcome::OtWin;
            } else if (finish == FinishType::Shootout) {
                homeOut = Outcome::SoLoss;
                awayOut = Outcome::SoWin;
            } else {
                homeOut = Outcome::RegLoss;
                awayOut = Outcome::RegWin;
            }
        }

        g->setOutcomes(homeOut, awayOut);
        homeTeam->addOutcome(homeOut);
        awayTeam->addOutcome(awayOut);

        allRegularGames.push_back(g.get());
        playedGames.push_back(std::move(g));
    } else {
        auto g = std::make_unique<game>(homeTeam, awayTeam, 0, 0, false);
        g->setPlayed(false);
        g->setNeutralSite(neutral);
        allRegularGames.push_back(g.get());
        futureGames.push_back(std::move(g));
    }
}

void simulator::processPostseasonGame(const std::string& line) {
    if (line.empty()) return;

    auto tokens = splitCsvTokens(line);
    if (tokens.size() < 4) return;

    bool neutral = false;
    if (isNeutralToken(tokens.back())) {
        neutral = true;
        tokens.pop_back();
    }
    if (tokens.size() < 4) return;

    team* awayTeam = getTeam(tokens[0]);
    team* homeTeam = getTeam(tokens[1]);
    if (!homeTeam || !awayTeam) {
        std::cerr << "One or more invalid team in Postseason: " << line << std::endl;
        return;
    }

    unsigned int awayPts = 0;
    unsigned int homePts = 0;
    if (!parseUnsignedInt(tokens[2], awayPts) || !parseUnsignedInt(tokens[3], homePts)) {
        std::cerr << "Invalid scores in Postseason game line: " << line << std::endl;
        return;
    }

    auto g = std::make_unique<game>(homeTeam, awayTeam, homePts, awayPts, false);
    g->setSeasonType(game::post);
    g->setPlayed(true);
    g->setNeutralSite(neutral);

    FinishType finish = FinishType::Regulation;
    if (config.extraGameColumns == ExtraGameColumns::Finish && tokens.size() >= 5) {
        finish = parseFinishToken(tokens[4]);
        g->setFinishType(finish);
    }

    Outcome homeOut = Outcome::Tie;
    Outcome awayOut = Outcome::Tie;
    if (homePts > awayPts) {
        homeOut = (finish == FinishType::Overtime) ? Outcome::OtWin
                 : (finish == FinishType::Shootout) ? Outcome::SoWin
                                                    : Outcome::RegWin;
        awayOut = (finish == FinishType::Overtime) ? Outcome::OtLoss
                 : (finish == FinishType::Shootout) ? Outcome::SoLoss
                                                    : Outcome::RegLoss;
    } else if (awayPts > homePts) {
        awayOut = (finish == FinishType::Overtime) ? Outcome::OtWin
                 : (finish == FinishType::Shootout) ? Outcome::SoWin
                                                    : Outcome::RegWin;
        homeOut = (finish == FinishType::Overtime) ? Outcome::OtLoss
                 : (finish == FinishType::Shootout) ? Outcome::SoLoss
                                                    : Outcome::RegLoss;
    }
    g->setOutcomes(homeOut, awayOut);

    playedPostseasonGamePtrs.push_back(g.get());
    playedPostseasonGames.push_back(std::move(g));
}

std::vector<double> simulator::computeMatchupParams(const team* home, const team* away, bool neutral) const {
    const double leaguePpg = effectiveLeaguePpg();

    switch (config.simModel) {
    case SimModel::FixedWeights: {
        return config.fixedWeights;
    }
    case SimModel::Poisson: {
        double homeExp = 1.0;
        double awayExp = 1.0;
        if (leaguePpg > 0.0) {
            double hPf = 0.0, hPa = 0.0, hGp = 0.0;
            double aPf = 0.0, aPa = 0.0, aGp = 0.0;
            effectiveTeamStats(home, hPf, hPa, hGp);
            effectiveTeamStats(away, aPf, aPa, aGp);

            const double homePpg = hPf / std::max(1.0, hGp);
            const double awayPpg = aPf / std::max(1.0, aGp);
            const double homeDefPpg = hPa / std::max(1.0, hGp);
            const double awayDefPpg = aPa / std::max(1.0, aGp);

            homeExp = (homePpg * awayDefPpg) / (leaguePpg / 2.0);
            awayExp = (awayPpg * homeDefPpg) / (leaguePpg / 2.0);
        } else {
            homeExp = 2.0 * computeTeamStrength(home);
            awayExp = 2.0 * computeTeamStrength(away);
        }

        if (!neutral && config.homeAdvantage != 1.0) {
            homeExp *= config.homeAdvantage;
            awayExp /= config.homeAdvantage;
        }
        return {homeExp, awayExp};
    }
    case SimModel::Pythagorean: {
        const double pHomeStr = computeTeamStrength(home);
        const double pAwayStr = computeTeamStrength(away);
        const double oddsBias = neutral ? 1.0 : config.homeAdvantage;
        const double pHomeWin = computeLog5WinProb(pHomeStr, pAwayStr, oddsBias);

        double tieProb = 0.0;
        if (config.fixedWeights.size() == 3) {
            const double sum = config.fixedWeights[0] + config.fixedWeights[1] + config.fixedWeights[2];
            if (sum > 0.0) {
                tieProb = std::clamp(config.fixedWeights[2] / sum, 0.0, 1.0);
            }
        }

        const double decisivePool = 1.0 - tieProb;
        if (tieProb > 0.0) {
            return {decisivePool * pHomeWin, decisivePool * (1.0 - pHomeWin), tieProb};
        }
        return {pHomeWin, 1.0 - pHomeWin};
    }
    case SimModel::Normal: {
        const double defaultTeamMean = (leaguePpg > 0.0) ? (leaguePpg / 2.0) : 21.0;
        double homeMean = defaultTeamMean;
        double awayMean = defaultTeamMean;

        if (leaguePpg > 0.0) {
            double hPf = 0.0, hPa = 0.0, hGp = 0.0;
            double aPf = 0.0, aPa = 0.0, aGp = 0.0;
            effectiveTeamStats(home, hPf, hPa, hGp);
            effectiveTeamStats(away, aPf, aPa, aGp);

            const double homeOff = (hGp > 0.0)
                ? (hPf / hGp)
                : defaultTeamMean * (2.0 * computeTeamStrength(home));
            const double awayOff = (aGp > 0.0)
                ? (aPf / aGp)
                : defaultTeamMean * (2.0 * computeTeamStrength(away));
            const double homeDef = (hGp > 0.0)
                ? (hPa / hGp)
                : defaultTeamMean * (2.0 * (1.0 - computeTeamStrength(home)));
            const double awayDef = (aGp > 0.0)
                ? (aPa / aGp)
                : defaultTeamMean * (2.0 * (1.0 - computeTeamStrength(away)));

            homeMean = (homeOff * awayDef) / defaultTeamMean;
            awayMean = (awayOff * homeDef) / defaultTeamMean;
        } else {
            homeMean = defaultTeamMean * (2.0 * computeTeamStrength(home));
            awayMean = defaultTeamMean * (2.0 * computeTeamStrength(away));
        }

        if (!neutral && config.homeAdvantage != 1.0) {
            homeMean *= config.homeAdvantage;
            awayMean /= config.homeAdvantage;
        }
        return {homeMean, awayMean};
    }
    }

    return config.fixedWeights;
}

void simulator::precalculateProbability(game* g) {
    g->setProbability(computeMatchupParams(g->getHome(), g->getAway(), g->isNeutralSite()));
}

void simulator::resolveTiedGame(game* g,
                                unsigned int homeGoals,
                                unsigned int awayGoals,
                                bool trackGoals,
                                bool trackTouchdowns) {
    auto recordStats = [&](unsigned int hp, unsigned int ap, FinishType finish, Outcome hOut, Outcome aOut) {
        if (trackGoals) {
            g->getHome()->addProjectedGoals(hp, ap);
            g->getAway()->addProjectedGoals(ap, hp);
        }
        g->getHome()->addProjectedOutcome(hOut);
        g->getAway()->addProjectedOutcome(aOut);
        g->setSimulatedOutcome(hp, ap, finish, hOut, aOut);
        if (trackTouchdowns) {
            const unsigned int hTd = hp / 7u;
            const unsigned int aTd = ap / 7u;
            g->getHome()->addProjectedTouchdowns(hTd, aTd);
            g->getAway()->addProjectedTouchdowns(aTd, hTd);
            g->setSimulatedTouchdowns(hTd, aTd);
        }
    };

    for (const auto& stage : config.tieStages) {
        double wHome = stage.homeWinWeight;
        double wAway = stage.awayWinWeight;
        const double wContinue = stage.continueWeight;

        if (stage.strengthScaled) {
            const double decisionPool = wHome + wAway;
            const double pHomeStr = computeTeamStrength(g->getHome());
            const double pAwayStr = computeTeamStrength(g->getAway());
            const double stageBias = (!g->isNeutralSite() && wHome > 0.0 && wAway > 0.0)
                ? (wHome / wAway)
                : 1.0;
            const double pHomeWin = computeLog5WinProb(pHomeStr, pAwayStr, stageBias);
            wHome = decisionPool * pHomeWin;
            wAway = decisionPool * (1.0 - pHomeWin);
        }

        std::array<double, 3> weights = {wHome, wAway, wContinue};
        std::discrete_distribution<> dist(weights.begin(), weights.end());
        const int pick = dist(gen);

        if (pick == 0) {
            if (trackGoals && stage.countsTowardGoals) {
                ++homeGoals;
            }
            const FinishType finish = (stage.winnerOutcome == Outcome::SoWin)
                ? FinishType::Shootout
                : FinishType::Overtime;
            recordStats(homeGoals, awayGoals, finish, stage.winnerOutcome, stage.loserOutcome);
            return;
        }
        if (pick == 1) {
            if (trackGoals && stage.countsTowardGoals) {
                ++awayGoals;
            }
            const FinishType finish = (stage.winnerOutcome == Outcome::SoWin)
                ? FinishType::Shootout
                : FinishType::Overtime;
            recordStats(homeGoals, awayGoals, finish, stage.loserOutcome, stage.winnerOutcome);
            return;
        }
    }

    recordStats(homeGoals, awayGoals, FinishType::Regulation, Outcome::Tie, Outcome::Tie);
}

team* simulator::simulatePlayoffGame(team* home, team* away, bool neutral) {
    const auto params = computeMatchupParams(home, away, neutral);

    bool regTied = false;
    if (config.simModel == SimModel::Poisson) {
        const double homeMean = (params.size() >= 1) ? params[0] : 0.0;
        const double awayMean = (params.size() >= 2) ? params[1] : 0.0;
        const unsigned int hg = (homeMean > 0.0)
            ? static_cast<unsigned int>(std::poisson_distribution<int>(homeMean)(gen))
            : 0u;
        const unsigned int ag = (awayMean > 0.0)
            ? static_cast<unsigned int>(std::poisson_distribution<int>(awayMean)(gen))
            : 0u;
        if (hg > ag) return home;
        if (ag > hg) return away;
        regTied = true;
    } else if (config.simModel == SimModel::Normal) {
        const double homeMean = (params.size() >= 1) ? params[0] : 21.0;
        const double awayMean = (params.size() >= 2) ? params[1] : 21.0;
        const unsigned int hp = static_cast<unsigned int>(
            std::max(0.0, std::round(std::normal_distribution<double>(homeMean, config.normalStdDev)(gen))));
        const unsigned int ap = static_cast<unsigned int>(
            std::max(0.0, std::round(std::normal_distribution<double>(awayMean, config.normalStdDev)(gen))));
        if (hp > ap) return home;
        if (ap > hp) return away;
        regTied = true;
    } else {
        std::discrete_distribution<> d(params.begin(), params.end());
        const int result = d(gen);
        if (result == 0) return home;
        if (result == 1) return away;
        regTied = true;
    }

    if (regTied) {
        for (const auto& stage : config.playoffTieStages) {
            double wHome = stage.homeWinWeight;
            double wAway = stage.awayWinWeight;
            const double wContinue = stage.continueWeight;

            if (stage.strengthScaled) {
                const double decisionPool = wHome + wAway;
                const double pHomeStr = computeTeamStrength(home);
                const double pAwayStr = computeTeamStrength(away);
                const double stageBias = (!neutral && wHome > 0.0 && wAway > 0.0)
                    ? (wHome / wAway)
                    : 1.0;
                const double pHomeWin = computeLog5WinProb(pHomeStr, pAwayStr, stageBias);
                wHome = decisionPool * pHomeWin;
                wAway = decisionPool * (1.0 - pHomeWin);
            }

            std::array<double, 3> weights = {wHome, wAway, wContinue};
            std::discrete_distribution<> dist(weights.begin(), weights.end());
            const int pick = dist(gen);
            if (pick == 0) return home;
            if (pick == 1) return away;
        }
    }

    // Playoff games cannot end in a tie: decisive sudden-death OT fallback
    double pHome = 0.5;
    if (config.simModel != SimModel::FixedWeights) {
        const double oddsBias = neutral ? 1.0 : config.homeAdvantage;
        pHome = computeLog5WinProb(computeTeamStrength(home), computeTeamStrength(away), oddsBias);
    }
    std::bernoulli_distribution suddenDeath(pHome);
    return suddenDeath(gen) ? home : away;
}

void simulator::simulateOneFutureGame(game* g) {
    if (config.simModel == SimModel::Poisson) {
        const auto& probs = g->getProbability();
        const double homeMean = (probs.size() >= 1) ? probs[0] : 0.0;
        const double awayMean = (probs.size() >= 2) ? probs[1] : 0.0;

        const unsigned int homeGoals = (homeMean > 0.0)
            ? static_cast<unsigned int>(std::poisson_distribution<int>(homeMean)(gen))
            : 0u;
        const unsigned int awayGoals = (awayMean > 0.0)
            ? static_cast<unsigned int>(std::poisson_distribution<int>(awayMean)(gen))
            : 0u;

        if (homeGoals > awayGoals) {
            g->getHome()->addProjectedGoals(homeGoals, awayGoals);
            g->getAway()->addProjectedGoals(awayGoals, homeGoals);
            g->getHome()->addProjectedOutcome(Outcome::RegWin);
            g->getAway()->addProjectedOutcome(Outcome::RegLoss);
            g->setSimulatedOutcome(homeGoals, awayGoals, FinishType::Regulation, Outcome::RegWin, Outcome::RegLoss);
        } else if (awayGoals > homeGoals) {
            g->getHome()->addProjectedGoals(homeGoals, awayGoals);
            g->getAway()->addProjectedGoals(awayGoals, homeGoals);
            g->getHome()->addProjectedOutcome(Outcome::RegLoss);
            g->getAway()->addProjectedOutcome(Outcome::RegWin);
            g->setSimulatedOutcome(homeGoals, awayGoals, FinishType::Regulation, Outcome::RegLoss, Outcome::RegWin);
        } else {
            resolveTiedGame(g, homeGoals, awayGoals, true, false);
        }
        return;
    }

    if (config.simModel == SimModel::Normal) {
        const auto& probs = g->getProbability();
        const double homeMean = (probs.size() >= 1) ? probs[0] : 21.0;
        const double awayMean = (probs.size() >= 2) ? probs[1] : 21.0;

        std::normal_distribution<double> homeDist(homeMean, config.normalStdDev);
        std::normal_distribution<double> awayDist(awayMean, config.normalStdDev);

        const unsigned int homePts = static_cast<unsigned int>(std::max(0.0, std::round(homeDist(gen))));
        const unsigned int awayPts = static_cast<unsigned int>(std::max(0.0, std::round(awayDist(gen))));
        const bool trackTd = config.deriveTouchdownsFromPoints;

        if (homePts > awayPts) {
            g->getHome()->addProjectedGoals(homePts, awayPts);
            g->getAway()->addProjectedGoals(awayPts, homePts);
            g->getHome()->addProjectedOutcome(Outcome::RegWin);
            g->getAway()->addProjectedOutcome(Outcome::RegLoss);
            g->setSimulatedOutcome(homePts, awayPts, FinishType::Regulation, Outcome::RegWin, Outcome::RegLoss);
            if (trackTd) {
                const unsigned int hTd = homePts / 7u;
                const unsigned int aTd = awayPts / 7u;
                g->getHome()->addProjectedTouchdowns(hTd, aTd);
                g->getAway()->addProjectedTouchdowns(aTd, hTd);
                g->setSimulatedTouchdowns(hTd, aTd);
            }
        } else if (awayPts > homePts) {
            g->getHome()->addProjectedGoals(homePts, awayPts);
            g->getAway()->addProjectedGoals(awayPts, homePts);
            g->getHome()->addProjectedOutcome(Outcome::RegLoss);
            g->getAway()->addProjectedOutcome(Outcome::RegWin);
            g->setSimulatedOutcome(homePts, awayPts, FinishType::Regulation, Outcome::RegLoss, Outcome::RegWin);
            if (trackTd) {
                const unsigned int hTd = homePts / 7u;
                const unsigned int aTd = awayPts / 7u;
                g->getHome()->addProjectedTouchdowns(hTd, aTd);
                g->getAway()->addProjectedTouchdowns(aTd, hTd);
                g->setSimulatedTouchdowns(hTd, aTd);
            }
        } else {
            resolveTiedGame(g, homePts, awayPts, true, trackTd);
        }
        return;
    }

    const auto& weights = g->getProbability();
    std::discrete_distribution<> d(weights.begin(), weights.end());
    const int result = d(gen);
    switch (result) {
    case 0:
        g->getHome()->addProjectedOutcome(Outcome::RegWin);
        g->getAway()->addProjectedOutcome(Outcome::RegLoss);
        g->setSimulatedOutcome(1, 0, FinishType::Regulation, Outcome::RegWin, Outcome::RegLoss);
        break;
    case 1:
        g->getHome()->addProjectedOutcome(Outcome::RegLoss);
        g->getAway()->addProjectedOutcome(Outcome::RegWin);
        g->setSimulatedOutcome(0, 1, FinishType::Regulation, Outcome::RegLoss, Outcome::RegWin);
        break;
    case 2:
        resolveTiedGame(g, 0, 0, false, false);
        break;
    default:
        std::cerr << "simulateOneFutureGame() failure" << std::endl;
        break;
    }
}

std::unique_ptr<simulator> simulator::cloneForWorker(std::istream& dummyStream, unsigned int workerSeed) const {
    auto worker = std::make_unique<simulator>(dummyStream, config);
    worker->cliOverridesApplied = true;
    worker->points = points;
    worker->preseasonPoints = preseasonPoints;
    worker->preseasonGamesCount = preseasonGamesCount;
    worker->seasonLengthCached = seasonLengthCached;
    worker->recordLabels = recordLabels;
    worker->playoffStructure = playoffStructure;
    worker->seed(workerSeed);

    std::unordered_map<const conference*, conference*> confMap;
    for (const auto& c : conferences) {
        conference* cloned = worker->createConference(c->getName());
        confMap[c.get()] = cloned;
    }

    std::unordered_map<const division*, division*> divMap;
    for (const auto& d : divisions) {
        division* cloned = worker->createDivision(d->getName());
        divMap[d.get()] = cloned;
        if (d->getConference()) {
            auto it = confMap.find(d->getConference());
            if (it != confMap.end()) {
                it->second->addDivision(cloned);
            }
        }
    }

    std::unordered_map<const team*, team*> teamMap;
    for (const auto& t : teamStorage) {
        team* cloned = worker->createTeam(t->getName());
        cloned->copyRealStateFrom(*t);
        teamMap[t.get()] = cloned;
        if (t->getDivision()) {
            auto it = divMap.find(t->getDivision());
            if (it != divMap.end()) {
                it->second->addTeam(cloned);
            }
        } else if (t->getConference()) {
            auto it = confMap.find(t->getConference());
            if (it != confMap.end()) {
                cloned->setConference(it->second);
            }
        }
    }

    auto cloneGame = [&](const game* src) {
        team* h = teamMap[src->getHome()];
        team* a = teamMap[src->getAway()];
        auto g = std::make_unique<game>(h, a, src->getHomePoints(), src->getAwayPoints(), false);
        g->setPlayed(src->isPlayed());
        g->setNeutralSite(src->isNeutralSite());
        g->setFinishType(src->getFinishType());
        g->setTouchdowns(src->getHomeTouchdowns(), src->getAwayTouchdowns());
        g->setOutcomes(src->getHomeOutcome(), src->getAwayOutcome());
        g->setProbability(src->getProbability());
        g->setSeasonType(src->getSeasonType());
        return g;
    };

    for (const auto* g : allRegularGames) {
        auto cloned = cloneGame(g);
        worker->allRegularGames.push_back(cloned.get());
        if (g->isPlayed()) {
            worker->playedGames.push_back(std::move(cloned));
        } else {
            worker->futureGames.push_back(std::move(cloned));
        }
    }

    for (const auto* g : playedPostseasonGamePtrs) {
        auto cloned = cloneGame(g);
        worker->playedPostseasonGamePtrs.push_back(cloned.get());
        worker->playedPostseasonGames.push_back(std::move(cloned));
    }

    return worker;
}

void simulator::runSimulationLoop(unsigned long long runs, bool reportProgress) {
    const bool runPlayoffs = config.playoffs.enabled && playoffStructure.maxSeedsPerBracket > 0;

    auto checkpoint = runs / 20;
    if (checkpoint < 1) checkpoint = 1;
    const auto startTime = std::clock();

    for (auto& r : recordLabels) {
        r.first = false;
    }

    for (unsigned long long run = 0; run < runs; ++run) {
        if (reportProgress && run % checkpoint == 0) {
            std::cerr << run << " runs complete in "
                      << static_cast<double>(std::clock() - startTime) / static_cast<double>(CLOCKS_PER_SEC)
                      << "seconds." << std::endl;
        }

        for (auto* t : teams) {
            t->cleanupProjections();
        }

        for (auto& g : futureGames) {
            simulateOneFutureGame(g.get());
        }

        for (auto* t : teams) {
            const auto bucket = calculateRecordBucketFromResults(t->getResults(), t->getProjectedResults());
            if (bucket < recordLabels.size()) {
                t->incrementRecordBucket(bucket);
                recordLabels[bucket].first = true;
            }
        }

        sortTeams();

        if (runPlayoffs) {
            PlayoffContext pctx{
                config,
                teams,
                conferences,
                divisions,
                playedPostseasonGamePtrs,
                [this](std::vector<team*>& group, bool isWildcard) { sortGroup(group, isWildcard); },
                [this](team* h, team* a, bool neutral) { return simulatePlayoffGame(h, a, neutral); }
            };
            simulatePostseason(pctx, playoffStructure);
        }
    }
}

void simulator::simulateFutureGames(unsigned long long runs) {
    totalRuns = runs;

    if (config.outputPositionBuckets) {
        if (divisions.empty()) {
            for (auto* t : teams) {
                t->initializePositionBuckets(static_cast<unsigned int>(teams.size()));
            }
        } else {
            for (const auto& d : divisions) {
                auto divTeams = d->getDivisionTeams();
                for (auto* t : divTeams) {
                    t->initializePositionBuckets(static_cast<unsigned int>(divTeams.size()));
                }
            }
        }
    }

    playoffStructure = computePlayoffStructure(config, teams, conferences, divisions);
    const bool runPlayoffs = config.playoffs.enabled && playoffStructure.maxSeedsPerBracket > 0;
    if (runPlayoffs) {
        for (auto* t : teams) {
            t->initializePlayoffBuckets(playoffStructure.maxSeedsPerBracket, playoffStructure.totalRounds);
        }
    }

    if (config.threads <= 1 || runs <= 1) {
        runSimulationLoop(runs, true);
        return;
    }

    const std::size_t numWorkers = static_cast<std::size_t>(
        std::min<unsigned long long>(config.threads, runs));

    // Derive deterministic per-worker seeds from parent PRNG before spawning threads
    std::vector<unsigned int> workerSeeds(numWorkers);
    for (std::size_t w = 0; w < numWorkers; ++w) {
        workerSeeds[w] = gen();
    }

    std::vector<std::istringstream> dummyStreams(numWorkers);
    std::vector<std::unique_ptr<simulator>> workers;
    workers.reserve(numWorkers);
    for (std::size_t w = 0; w < numWorkers; ++w) {
        workers.push_back(cloneForWorker(dummyStreams[w], workerSeeds[w]));
    }

    const unsigned long long baseRuns = runs / numWorkers;
    const unsigned long long remainder = runs % numWorkers;

    std::vector<std::thread> pool;
    pool.reserve(numWorkers);
    for (std::size_t w = 0; w < numWorkers; ++w) {
        const unsigned long long wRuns = baseRuns + (w < remainder ? 1ULL : 0ULL);
        pool.emplace_back([&, w, wRuns]() {
            workers[w]->runSimulationLoop(wRuns, false);
        });
    }

    for (auto& th : pool) {
        th.join();
    }

    for (auto& r : recordLabels) {
        r.first = false;
    }

    for (std::size_t w = 0; w < numWorkers; ++w) {
        const auto& worker = workers[w];
        for (std::size_t i = 0; i < teamStorage.size(); ++i) {
            teamStorage[i]->mergeAccumulatedBucketsFrom(*worker->teamStorage[i]);
        }
        const std::size_t lblSz = std::min(recordLabels.size(), worker->recordLabels.size());
        for (std::size_t b = 0; b < lblSz; ++b) {
            if (worker->recordLabels[b].first) {
                recordLabels[b].first = true;
            }
        }
    }

    // Deterministically order parent teams by expected record bucket descending, then name ascending
    auto expectedBucket = [](const team* t) -> double {
        const auto& rb = t->getRecordBuckets();
        double weighted = 0.0;
        double count = 0.0;
        for (std::size_t i = 0; i < rb.size(); ++i) {
            weighted += static_cast<double>(i) * static_cast<double>(rb[i]);
            count += static_cast<double>(rb[i]);
        }
        return (count > 0.0) ? (weighted / count) : 0.0;
    };
    std::sort(teams.begin(), teams.end(), [&](const team* a, const team* b) {
        const double ea = expectedBucket(a);
        const double eb = expectedBucket(b);
        if (std::abs(ea - eb) > 1e-12) return ea > eb;
        return a->getName() < b->getName();
    });
}

void simulator::breakTie(std::vector<team*>::iterator first,
                         std::vector<team*>::iterator last,
                         bool isWildcard) {
    TiebreakerContext ctx{config, teams, allRegularGames, gen};
    breakTies(first, last, ctx, isWildcard);
}

void simulator::sortGroup(std::vector<team*>& group, bool isWildcard) {
    auto primaryComp = [this](const team* a, const team* b) {
        return calculatePrimarySortKey(a) > calculatePrimarySortKey(b);
    };
    auto samePrimaryKey = [this](const team* a, const team* b) {
        return std::abs(calculatePrimarySortKey(a) - calculatePrimarySortKey(b)) <= 1e-12;
    };

    std::sort(group.begin(), group.end(), primaryComp);

    if (!config.tiebreakers.empty()) {
        std::size_t n = group.size();
        std::size_t i = 0;
        while (i < n) {
            std::size_t j = i + 1;
            while (j < n && samePrimaryKey(group[j], group[i])) ++j;
            if (j - i > 1) {
                auto first = group.begin() + static_cast<std::ptrdiff_t>(i);
                auto last = group.begin() + static_cast<std::ptrdiff_t>(j);
                breakTie(first, last, isWildcard);
            }
            i = j;
        }
    }
}

void simulator::sortTeams() {
    auto primaryComp = [this](const team* a, const team* b) {
        return calculatePrimarySortKey(a) > calculatePrimarySortKey(b);
    };
    auto samePrimaryKey = [this](const team* a, const team* b) {
        return std::abs(calculatePrimarySortKey(a) - calculatePrimarySortKey(b)) <= 1e-12;
    };

    std::sort(teams.begin(), teams.end(), primaryComp);

    if (!config.tiebreakers.empty()) {
        std::size_t n = teams.size();
        std::size_t i = 0;
        while (i < n) {
            std::size_t j = i + 1;
            while (j < n && samePrimaryKey(teams[j], teams[i])) ++j;
            if (j - i > 1) {
                auto first = teams.begin() + static_cast<std::ptrdiff_t>(i);
                auto last = teams.begin() + static_cast<std::ptrdiff_t>(j);
                const bool wildcard = (config.multiTeamMode == MultiTeamTieMode::NflEliminateAndRestart) &&
                                      spansMultipleDivisions(first, last);
                breakTie(first, last, wildcard);
            }
            i = j;
        }
    }

    if (!config.outputPositionBuckets) return;

    if (divisions.empty()) {
        for (std::size_t p = 0; p < teams.size(); ++p) {
            teams[p]->incrementPositionBucket(static_cast<unsigned int>(p));
        }
    } else {
        for (const auto& d : divisions) {
            auto divTeams = d->getDivisionTeams();
            sortGroup(divTeams, false);
            for (std::size_t p = 0; p < divTeams.size(); ++p) {
                divTeams[p]->incrementPositionBucket(static_cast<unsigned int>(p));
            }
        }
    }
}

void simulator::output() {
    if (config.outputFormat == OutputFormat::Json) {
        outputJson();
    } else {
        outputCsv();
    }
}

void simulator::outputJson() {
    const auto savedFlags = std::cout.flags();
    const auto savedPrec = std::cout.precision();

    auto pctValue = [this](unsigned int count) -> double {
        return (totalRuns > 0)
            ? (static_cast<double>(count) * 100.0 / static_cast<double>(totalRuns))
            : 0.0;
    };

    const double ppg = playedGames.empty()
        ? 0.0
        : static_cast<double>(points) / static_cast<double>(playedGames.size());

    std::cout << "{\n";
    std::cout << "  \"summary\": {\n";
    std::cout << "    \"preset\": " << jsonEscape(config.presetName) << ",\n";
    std::cout << "    \"runs\": " << totalRuns << ",\n";
    std::cout << "    \"threads\": " << config.threads << ",\n";
    std::cout << "    \"ppg\": " << std::fixed << std::setprecision(4) << ppg << ",\n";
    std::cout << "    \"total_league_games\": " << (playedGames.size() + futureGames.size()) << ",\n";
    std::cout << "    \"league_games_played\": " << playedGames.size() << ",\n";
    std::cout << "    \"team_count\": " << teams.size() << ",\n";
    std::cout << "    \"team_season_length\": " << seasonLengthCached << "\n";
    std::cout << "  },\n";

    if (!conferences.empty()) {
        std::cout << "  \"conferences\": [\n";
        for (std::size_t ci = 0; ci < conferences.size(); ++ci) {
            const auto& c = conferences[ci];
            std::cout << "    {\"name\": " << jsonEscape(c->getName()) << ", \"divisions\": [";
            const auto& cDivs = c->getDivisions();
            for (std::size_t di = 0; di < cDivs.size(); ++di) {
                if (di > 0) std::cout << ", ";
                std::cout << jsonEscape(cDivs[di]->getName());
            }
            std::cout << "]}" << (ci + 1 < conferences.size() ? "," : "") << "\n";
        }
        std::cout << "  ],\n";
    }

    if (!divisions.empty()) {
        std::cout << "  \"divisions\": [\n";
        for (std::size_t di = 0; di < divisions.size(); ++di) {
            const auto& d = divisions[di];
            std::cout << "    {\"name\": " << jsonEscape(d->getName()) << ", \"conference\": ";
            if (d->getConference()) std::cout << jsonEscape(d->getConference()->getName());
            else std::cout << "null";
            std::cout << ", \"teams\": [";
            const auto dTeams = d->getDivisionTeams();
            for (std::size_t ti = 0; ti < dTeams.size(); ++ti) {
                if (ti > 0) std::cout << ", ";
                std::cout << jsonEscape(dTeams[ti]->getName());
            }
            std::cout << "]}" << (di + 1 < divisions.size() ? "," : "") << "\n";
        }
        std::cout << "  ],\n";
    }

    const bool hasPlayoffs = config.playoffs.enabled && config.outputPlayoffOdds &&
                             playoffStructure.maxSeedsPerBracket > 0;

    std::cout << "  \"teams\": [\n";
    for (std::size_t ti = 0; ti < teams.size(); ++ti) {
        const team* t = teams[ti];
        const double pfpg = static_cast<double>(t->getPointsFor()) / std::max(1u, t->getGamesPlayed());
        const double papg = static_cast<double>(t->getPointsAgainst()) / std::max(1u, t->getGamesPlayed());

        std::cout << "    {\n";
        std::cout << "      \"name\": " << jsonEscape(t->getName()) << ",\n";
        std::cout << "      \"conference\": "
                  << (t->getConference() ? jsonEscape(t->getConference()->getName()) : "null") << ",\n";
        std::cout << "      \"division\": "
                  << (t->getDivision() ? jsonEscape(t->getDivision()->getName()) : "null") << ",\n";
        std::cout << "      \"pfpg\": " << std::fixed << std::setprecision(4) << pfpg << ",\n";
        std::cout << "      \"papg\": " << std::fixed << std::setprecision(4) << papg;

        if (config.outputRecordBuckets) {
            std::cout << ",\n      \"record_buckets\": {";
            bool firstBucket = true;
            for (std::size_t i = 0; i < recordLabels.size(); ++i) {
                if (!recordLabels[i].first) continue;
                if (!firstBucket) std::cout << ", ";
                firstBucket = false;
                std::cout << jsonEscape(recordLabels[i].second) << ": " << t->getRecordBuckets()[i];
            }
            std::cout << "}";
        }

        if (config.outputPositionBuckets) {
            std::cout << ",\n      \"position_scope\": "
                      << jsonEscape(divisions.empty() ? "league" : "division") << ",\n";
            std::cout << "      \"position_pcts\": [";
            const auto& pb = t->getPositionBuckets();
            for (std::size_t p = 0; p < pb.size(); ++p) {
                if (p > 0) std::cout << ", ";
                std::cout << std::fixed << std::setprecision(2) << pctValue(pb[p]);
            }
            std::cout << "]";
        }

        if (hasPlayoffs) {
            std::cout << ",\n      \"playoffs\": {\n";
            std::cout << "        \"made_playoffs_pct\": " << std::fixed << std::setprecision(2)
                      << pctValue(t->getPlayoffBerths()) << ",\n";
            std::cout << "        \"seed_pcts\": {";
            const auto& sb = t->getSeedBuckets();
            for (unsigned int s = 0; s < playoffStructure.maxSeedsPerBracket; ++s) {
                if (s > 0) std::cout << ", ";
                std::cout << jsonEscape("Seed" + std::to_string(s + 1)) << ": "
                          << std::fixed << std::setprecision(2)
                          << pctValue((s < sb.size()) ? sb[s] : 0u);
            }
            std::cout << "},\n";

            std::cout << "        \"round_pcts\": {";
            const auto& rb = t->getRoundBuckets();
            bool firstRound = true;
            for (std::size_t r = 1; r < playoffStructure.roundLabels.size(); ++r) {
                if (!firstRound) std::cout << ", ";
                firstRound = false;
                std::cout << jsonEscape(playoffStructure.roundLabels[r]) << ": "
                          << std::fixed << std::setprecision(2)
                          << pctValue((r < rb.size()) ? rb[r] : 0u);
            }
            std::cout << "},\n";

            std::cout << "        \"champion_pct\": " << std::fixed << std::setprecision(2)
                      << pctValue(t->getChampionships()) << "\n";
            std::cout << "      }";
        }

        std::cout << "\n    }" << (ti + 1 < teams.size() ? "," : "") << "\n";
    }
    std::cout << "  ]\n";
    std::cout << "}\n";

    std::cout.flags(savedFlags);
    std::cout.precision(savedPrec);
}

void simulator::outputCsv() {
    if (config.outputRecordBuckets) {
        std::cout << "Team,";
        for (const auto& r : recordLabels) {
            if (r.first) {
                std::cout << r.second << ',';
            }
        }
        std::cout << std::endl;

        for (const auto* t : teams) {
            std::cout << t->getName() << ',';
            for (std::size_t i = 0; i < recordLabels.size(); ++i) {
                if (recordLabels[i].first) {
                    std::cout << t->getRecordBuckets()[i] << ',';
                }
            }
            std::cout << std::endl;
        }
    }

    const auto savedFlags = std::cout.flags();
    const auto savedPrec = std::cout.precision();

    auto printPct = [this](unsigned int count) {
        const double pct = (totalRuns > 0)
            ? (static_cast<double>(count) * 100.0 / static_cast<double>(totalRuns))
            : 0.0;
        std::cout << std::fixed << std::setprecision(1) << pct << "%,";
    };

    if (config.outputPositionBuckets) {
        std::cout << std::endl;
        if (divisions.empty()) {
            std::cout << "Team,";
            for (std::size_t p = 1; p <= teams.size(); ++p) {
                std::cout << p << ',';
            }
            std::cout << std::endl;

            for (const auto* t : teams) {
                std::cout << t->getName() << ',';
                for (std::size_t p = 0; p < teams.size(); ++p) {
                    printPct(t->getPositionBuckets()[p]);
                }
                std::cout << std::endl;
            }
        } else {
            for (const auto& d : divisions) {
                auto divTeams = d->getDivisionTeams();
                std::cout << d->getName() << std::endl;
                std::cout << "Team,";
                for (std::size_t p = 1; p <= divTeams.size(); ++p) {
                    std::cout << p << ',';
                }
                std::cout << std::endl;

                for (const auto* t : divTeams) {
                    std::cout << t->getName() << ',';
                    for (std::size_t p = 0; p < divTeams.size(); ++p) {
                        printPct(t->getPositionBuckets()[p]);
                    }
                    std::cout << std::endl;
                }
                std::cout << std::endl;
            }
        }
    }

    if (config.playoffs.enabled && config.outputPlayoffOdds && playoffStructure.maxSeedsPerBracket > 0) {
        auto emitSeedTable = [&](const std::string& header, const std::vector<team*>& group) {
            std::cout << std::endl << header << std::endl;
            std::cout << "Team,MadePlayoffs,";
            for (unsigned int s = 1; s <= playoffStructure.maxSeedsPerBracket; ++s) {
                std::cout << "Seed" << s << ',';
            }
            std::cout << std::endl;

            for (const auto* t : group) {
                std::cout << t->getName() << ',';
                printPct(t->getPlayoffBerths());
                const auto& sb = t->getSeedBuckets();
                for (unsigned int s = 0; s < playoffStructure.maxSeedsPerBracket; ++s) {
                    printPct((s < sb.size()) ? sb[s] : 0u);
                }
                std::cout << std::endl;
            }
        };

        if (playoffStructure.multiConference) {
            for (const auto& conf : conferences) {
                emitSeedTable("Playoff Seeding (" + conf->getName() + ")", conf->getConferenceTeams());
            }
        } else {
            emitSeedTable("Playoff Seeding", teams);
        }

        std::cout << std::endl << "Playoff Odds" << std::endl;
        std::cout << "Team,MadePlayoffs,";
        for (std::size_t r = 1; r < playoffStructure.roundLabels.size(); ++r) {
            std::cout << playoffStructure.roundLabels[r] << ',';
        }
        std::cout << "Champion," << std::endl;

        for (const auto* t : teams) {
            std::cout << t->getName() << ',';
            printPct(t->getPlayoffBerths());
            const auto& rb = t->getRoundBuckets();
            for (std::size_t r = 1; r < playoffStructure.roundLabels.size(); ++r) {
                printPct((r < rb.size()) ? rb[r] : 0u);
            }
            printPct(t->getChampionships());
            std::cout << std::endl;
        }
    }

    std::cout.flags(savedFlags);
    std::cout.precision(savedPrec);
}

team* simulator::getTeam(const std::string& name) const {
    auto it = std::find_if(teams.begin(), teams.end(),
                           [&name](const team* t) { return t && t->getName() == name; });
    return (it != teams.end()) ? *it : nullptr;
}

division* simulator::getDivision(const std::string& name) const {
    auto it = std::find_if(divisions.begin(), divisions.end(),
                           [&name](const std::unique_ptr<division>& d) { return d && d->getName() == name; });
    return (it != divisions.end()) ? it->get() : nullptr;
}

conference* simulator::getConference(const std::string& name) const {
    auto it = std::find_if(conferences.begin(), conferences.end(),
                           [&name](const std::unique_ptr<conference>& c) { return c && c->getName() == name; });
    return (it != conferences.end()) ? it->get() : nullptr;
}

} // namespace SIMULATOR
