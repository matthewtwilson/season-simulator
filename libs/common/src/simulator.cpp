#include "../simulator.h"
#include "../conference.h"
#include "../division.h"
#include "../game.h"
#include "../team.h"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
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
    , totalRuns(0)
    , gen(std::random_device{}())
    , config(std::move(initialConfig))
    , file(infile)
    , cliOverrideLines(std::move(overrides))
    , scheduleBaseDir(std::move(baseDir))
    , cliOverridesApplied(false)
{
}

simulator::~simulator() = default;

void simulator::seed(unsigned int s) {
    gen.seed(s);
}

const LeagueConfig& simulator::getConfig() const {
    return config;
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

game* simulator::createGame(team* home, team* away, unsigned int home_points, unsigned int away_points, bool preseason) {
    auto ptr = std::make_unique<game>(home, away, home_points, away_points, preseason);
    game* raw = ptr.get();
    if (preseason) {
        // Preseason games handled separately when enabled
    }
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
    std::cout << "PPG: " << ppg << std::endl;
    std::cout << "Total League Games: " << playedGames.size() + futureGames.size() << std::endl;
    std::cout << "League Games Played: " << playedGames.size() << std::endl;
    std::cout << "Teams: " << teams.size() << std::endl;

    unsigned int seasonLength = 0;
    if (!teams.empty()) {
        seasonLength = static_cast<unsigned int>(
            ((2 * (playedGames.size() + futureGames.size())) + teams.size() - 1) / teams.size());
    }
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
    std::cerr << "unimplemented" << std::endl;
    std::cout << "adding preseason game " << line << std::endl;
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

        playedGames.push_back(std::move(g));
    } else {
        auto g = std::make_unique<game>(homeTeam, awayTeam, 0, 0, false);
        g->setPlayed(false);
        g->setNeutralSite(neutral);
        futureGames.push_back(std::move(g));
    }
}

void simulator::processPostseasonGame(const std::string& line) {
    if (line.empty()) return;
    std::cerr << "unimplemented" << std::endl;
    std::cout << "adding Postseason Game " << line << std::endl;
}

void simulator::precalculateProbability(game* g) {
    switch (config.simModel) {
    case SimModel::FixedWeights: {
        g->setProbability(config.fixedWeights);
        break;
    }
    case SimModel::Poisson: {
        const double leaguePpg = playedGames.empty()
            ? 0.0
            : static_cast<double>(points) / static_cast<double>(playedGames.size());

        double homeExp = 1.0;
        double awayExp = 1.0;
        if (leaguePpg > 0.0) {
            const double homePpg = static_cast<double>(g->getHome()->getPointsFor()) /
                                   std::max(1u, g->getHome()->getGamesPlayed());
            const double awayPpg = static_cast<double>(g->getAway()->getPointsFor()) /
                                   std::max(1u, g->getAway()->getGamesPlayed());
            const double homeDefPpg = static_cast<double>(g->getHome()->getPointsAgainst()) /
                                      std::max(1u, g->getHome()->getGamesPlayed());
            const double awayDefPpg = static_cast<double>(g->getAway()->getPointsAgainst()) /
                                      std::max(1u, g->getAway()->getGamesPlayed());

            homeExp = (homePpg * awayDefPpg) / (leaguePpg / 2.0);
            awayExp = (awayPpg * homeDefPpg) / (leaguePpg / 2.0);
        }

        if (!g->isNeutralSite() && config.homeAdvantage != 1.0) {
            homeExp *= config.homeAdvantage;
            awayExp /= config.homeAdvantage;
        }

        g->setProbability({homeExp, awayExp});
        break;
    }
    case SimModel::Pythagorean:
    case SimModel::Normal:
        // Full Pythagorean and Normal models are implemented in Milestone 3;
        // default to balanced weights if invoked before then.
        g->setProbability(config.fixedWeights);
        break;
    }
}

void simulator::resolveTiedGame(game* g, unsigned int homeGoals, unsigned int awayGoals, bool trackGoals) {
    for (const auto& stage : config.tieStages) {
        std::array<double, 3> weights = {stage.homeWinWeight, stage.awayWinWeight, stage.continueWeight};
        std::discrete_distribution<> dist(weights.begin(), weights.end());
        int pick = dist(gen);

        if (pick == 0) {
            if (trackGoals && stage.countsTowardGoals) {
                ++homeGoals;
            }
            const FinishType finish = (stage.winnerOutcome == Outcome::SoWin)
                ? FinishType::Shootout
                : FinishType::Overtime;
            if (trackGoals) {
                g->getHome()->addProjectedGoals(homeGoals, awayGoals);
                g->getAway()->addProjectedGoals(awayGoals, homeGoals);
            }
            g->getHome()->addProjectedOutcome(stage.winnerOutcome);
            g->getAway()->addProjectedOutcome(stage.loserOutcome);
            g->setSimulatedOutcome(homeGoals, awayGoals, finish, stage.winnerOutcome, stage.loserOutcome);
            return;
        }
        if (pick == 1) {
            if (trackGoals && stage.countsTowardGoals) {
                ++awayGoals;
            }
            const FinishType finish = (stage.winnerOutcome == Outcome::SoWin)
                ? FinishType::Shootout
                : FinishType::Overtime;
            if (trackGoals) {
                g->getHome()->addProjectedGoals(homeGoals, awayGoals);
                g->getAway()->addProjectedGoals(awayGoals, homeGoals);
            }
            g->getHome()->addProjectedOutcome(stage.loserOutcome);
            g->getAway()->addProjectedOutcome(stage.winnerOutcome);
            g->setSimulatedOutcome(homeGoals, awayGoals, finish, stage.loserOutcome, stage.winnerOutcome);
            return;
        }
        // pick == 2: continue to next tie-resolution stage
    }

    // No stage decided a winner (e.g., soccer draws or final stage continue weight)
    if (trackGoals) {
        g->getHome()->addProjectedGoals(homeGoals, awayGoals);
        g->getAway()->addProjectedGoals(awayGoals, homeGoals);
    }
    g->getHome()->addProjectedOutcome(Outcome::Tie);
    g->getAway()->addProjectedOutcome(Outcome::Tie);
    g->setSimulatedOutcome(homeGoals, awayGoals, FinishType::Regulation, Outcome::Tie, Outcome::Tie);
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
            resolveTiedGame(g, homeGoals, awayGoals, true);
        }
        return;
    }

    // FixedWeights (and fallback before Milestone 3 adds Pythagorean/Normal)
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
        resolveTiedGame(g, 0, 0, false);
        break;
    default:
        std::cerr << "simulateOneFutureGame() failure" << std::endl;
        break;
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

    auto checkpoint = runs / 20;
    if (checkpoint < 1) checkpoint = 1;
    const auto startTime = std::clock();

    for (auto& r : recordLabels) {
        r.first = false;
    }

    for (unsigned long long run = 0; run < runs; ++run) {
        if (run % checkpoint == 0) {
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
    }
}

int simulator::headToHeadPointsBetween(const team* a, const team* b) const {
    int pts = 0;
    auto accumulate = [&](const std::vector<std::unique_ptr<game>>& pool) {
        for (const auto& g : pool) {
            if (g->getHome() == a && g->getAway() == b) {
                pts += static_cast<int>(config.outcomePoints[static_cast<std::size_t>(g->getEffectiveHomeOutcome())]);
            } else if (g->getAway() == a && g->getHome() == b) {
                pts += static_cast<int>(config.outcomePoints[static_cast<std::size_t>(g->getEffectiveAwayOutcome())]);
            }
        }
    };
    accumulate(playedGames);
    accumulate(futureGames);
    return pts;
}

int simulator::headToHeadMiniTablePoints(const team* target,
                                         std::vector<team*>::iterator first,
                                         std::vector<team*>::iterator last) const {
    int pts = 0;
    for (auto it = first; it != last; ++it) {
        if (*it != target) {
            pts += headToHeadPointsBetween(target, *it);
        }
    }
    return pts;
}

void simulator::breakTie(std::vector<team*>::iterator first, std::vector<team*>::iterator last) {
    const std::size_t sz = static_cast<std::size_t>(std::distance(first, last));
    if (sz <= 1) return;

    // Pre-generate deterministic-for-this-call random keys if CoinFlip fallback is enabled
    std::unordered_map<const team*, std::uint32_t> coinKeys;
    if (config.finalFallback == FinalFallback::CoinFlip) {
        for (auto it = first; it != last; ++it) {
            coinKeys[*it] = gen();
        }
    }

    // Handle 2-team H2H first if H2H is the first rule and twoTeamOnlyH2h is set
    // (preserves exact ClubSoccer behavior where 2-team H2H breaks immediately and 3+ teams skip H2H)
    std::size_t startRuleIdx = 0;
    if (!config.tiebreakers.empty() && config.tiebreakers[0] == TiebreakerRule::HeadToHead && config.twoTeamOnlyH2h) {
        startRuleIdx = 1;
        if (sz == 2) {
            team* a = *first;
            team* b = *(first + 1);
            const int aPts = headToHeadPointsBetween(a, b);
            const int bPts = headToHeadPointsBetween(b, a);
            if (aPts != bPts) {
                if (bPts > aPts) std::iter_swap(first, first + 1);
                return;
            }
        }
    }

    auto compare = [&, this](team* A, team* B) -> bool {
        for (std::size_t idx = startRuleIdx; idx < config.tiebreakers.size(); ++idx) {
            const auto rule = config.tiebreakers[idx];
            switch (rule) {
            case TiebreakerRule::HeadToHead:
            case TiebreakerRule::HeadToHeadNhl: {
                if (config.twoTeamOnlyH2h && sz != 2) break;
                const int aPts = headToHeadMiniTablePoints(A, first, last);
                const int bPts = headToHeadMiniTablePoints(B, first, last);
                if (aPts != bPts) return aPts > bPts;
                break;
            }
            case TiebreakerRule::PointsPct: {
                const double aPct = getTeamPointsPct(A);
                const double bPct = getTeamPointsPct(B);
                if (std::abs(aPct - bPct) > 1e-12) return aPct > bPct;
                break;
            }
            case TiebreakerRule::RegulationWins: {
                const unsigned int aRw = A->getTotalOutcomeCount(Outcome::RegWin);
                const unsigned int bRw = B->getTotalOutcomeCount(Outcome::RegWin);
                if (aRw != bRw) return aRw > bRw;
                break;
            }
            case TiebreakerRule::RegulationAndOtWins: {
                const unsigned int aRow = A->getTotalOutcomeCount(Outcome::RegWin) + A->getTotalOutcomeCount(Outcome::OtWin);
                const unsigned int bRow = B->getTotalOutcomeCount(Outcome::RegWin) + B->getTotalOutcomeCount(Outcome::OtWin);
                if (aRow != bRow) return aRow > bRow;
                break;
            }
            case TiebreakerRule::TotalWins: {
                const unsigned int aW = A->getTotalOutcomeCount(Outcome::RegWin) +
                                        A->getTotalOutcomeCount(Outcome::OtWin) +
                                        A->getTotalOutcomeCount(Outcome::SoWin);
                const unsigned int bW = B->getTotalOutcomeCount(Outcome::RegWin) +
                                        B->getTotalOutcomeCount(Outcome::OtWin) +
                                        B->getTotalOutcomeCount(Outcome::SoWin);
                if (aW != bW) return aW > bW;
                break;
            }
            case TiebreakerRule::GoalDiff:
            case TiebreakerRule::NetPoints: {
                const int aGd = static_cast<int>(A->getPointsFor() + A->getProjectedPointsFor()) -
                                static_cast<int>(A->getPointsAgainst() + A->getProjectedPointsAgainst());
                const int bGd = static_cast<int>(B->getPointsFor() + B->getProjectedPointsFor()) -
                                static_cast<int>(B->getPointsAgainst() + B->getProjectedPointsAgainst());
                if (aGd != bGd) return aGd > bGd;
                break;
            }
            case TiebreakerRule::GoalsFor: {
                const unsigned int aGf = A->getPointsFor() + A->getProjectedPointsFor();
                const unsigned int bGf = B->getPointsFor() + B->getProjectedPointsFor();
                if (aGf != bGf) return aGf > bGf;
                break;
            }
            case TiebreakerRule::NetTouchdowns: {
                const int aTd = static_cast<int>(A->getTouchdownsFor() + A->getProjectedTouchdownsFor()) -
                                static_cast<int>(A->getTouchdownsAgainst() + A->getProjectedTouchdownsAgainst());
                const int bTd = static_cast<int>(B->getTouchdownsFor() + B->getProjectedTouchdownsFor()) -
                                static_cast<int>(B->getTouchdownsAgainst() + B->getProjectedTouchdownsAgainst());
                if (aTd != bTd) return aTd > bTd;
                break;
            }
            case TiebreakerRule::Shutouts: {
                const unsigned int aSo = A->getRealShutouts() + A->getProjectedShutouts();
                const unsigned int bSo = B->getRealShutouts() + B->getProjectedShutouts();
                if (aSo != bSo) return aSo > bSo;
                break;
            }
            case TiebreakerRule::GdPlusShutouts: {
                const int aGd = static_cast<int>(A->getPointsFor() + A->getProjectedPointsFor()) -
                                static_cast<int>(A->getPointsAgainst() + A->getProjectedPointsAgainst());
                const int bGd = static_cast<int>(B->getPointsFor() + B->getProjectedPointsFor()) -
                                static_cast<int>(B->getPointsAgainst() + B->getProjectedPointsAgainst());
                const int aVal = aGd + static_cast<int>(A->getRealShutouts() + A->getProjectedShutouts());
                const int bVal = bGd + static_cast<int>(B->getRealShutouts() + B->getProjectedShutouts());
                if (aVal != bVal) return aVal > bVal;
                break;
            }
            default:
                // Remaining NFL-specific tiebreakers are added in Milestone 3.
                break;
            }
        }

        if (config.finalFallback == FinalFallback::CoinFlip) {
            if (coinKeys[A] != coinKeys[B]) return coinKeys[A] > coinKeys[B];
            return A->getName() < B->getName();
        }

        if (A != B) {
            std::cerr << "Resorted to deterministic fallback between " << A->getName() << " and " << B->getName() << std::endl;
        }
        return A->getName() < B->getName();
    };

    std::stable_sort(first, last, compare);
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
                breakTie(teams.begin() + static_cast<std::ptrdiff_t>(i),
                         teams.begin() + static_cast<std::ptrdiff_t>(j));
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
            std::sort(divTeams.begin(), divTeams.end(), primaryComp);

            if (!config.tiebreakers.empty()) {
                std::size_t dn = divTeams.size();
                std::size_t di = 0;
                while (di < dn) {
                    std::size_t dj = di + 1;
                    while (dj < dn && samePrimaryKey(divTeams[dj], divTeams[di])) ++dj;
                    if (dj - di > 1) {
                        breakTie(divTeams.begin() + static_cast<std::ptrdiff_t>(di),
                                 divTeams.begin() + static_cast<std::ptrdiff_t>(dj));
                    }
                    di = dj;
                }
            }

            for (std::size_t p = 0; p < divTeams.size(); ++p) {
                divTeams[p]->incrementPositionBucket(static_cast<unsigned int>(p));
            }
        }
    }
}

void simulator::output() {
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

    if (config.outputPositionBuckets) {
        const auto savedFlags = std::cout.flags();
        const auto savedPrec = std::cout.precision();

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
                    const double pct = (totalRuns > 0)
                        ? (static_cast<double>(t->getPositionBuckets()[p]) * 100.0 / static_cast<double>(totalRuns))
                        : 0.0;
                    std::cout << std::fixed << std::setprecision(1) << pct << "%,";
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
                        const double pct = (totalRuns > 0)
                            ? (static_cast<double>(t->getPositionBuckets()[p]) * 100.0 / static_cast<double>(totalRuns))
                            : 0.0;
                        std::cout << std::fixed << std::setprecision(1) << pct << "%,";
                    }
                    std::cout << std::endl;
                }
                std::cout << std::endl;
            }
        }

        std::cout.flags(savedFlags);
        std::cout.precision(savedPrec);
    }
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
