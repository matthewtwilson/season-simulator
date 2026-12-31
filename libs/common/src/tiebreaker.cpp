#include "../tiebreaker.h"
#include "../conference.h"
#include "../division.h"
#include "../game.h"
#include "../team.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace SIMULATOR {

namespace {

constexpr double kEps = 1e-12;

bool isWinOutcome(Outcome o) {
    return o == Outcome::RegWin || o == Outcome::OtWin || o == Outcome::SoWin;
}

bool isTieOutcome(Outcome o) {
    return o == Outcome::Tie;
}

double outcomeWinCredit(Outcome o) {
    if (isWinOutcome(o)) return 1.0;
    if (isTieOutcome(o)) return 0.5;
    return 0.0;
}

unsigned int teamTotalPoints(const team* t, const LeagueConfig& cfg) {
    unsigned int total = 0;
    const auto& real = t->getResults();
    const auto& proj = t->getProjectedResults();
    const std::size_t n = std::min({real.size(), proj.size(), kOutcomeCount});
    for (std::size_t i = 0; i < n; ++i) {
        total += (real[i] + proj[i]) * cfg.outcomePoints[i];
    }
    return total;
}

double teamPointsPct(const team* t, const LeagueConfig& cfg) {
    const unsigned int gp = t->getGamesPlayed() + t->getProjectedGamesPlayed();
    const unsigned int maxPpg = std::max(1u, cfg.maxPointsPerGame());
    if (gp == 0) return 0.0;
    return static_cast<double>(teamTotalPoints(t, cfg)) / static_cast<double>(gp * maxPpg);
}

struct TeamRecord {
    double winCredits = 0.0;
    unsigned int games = 0;
};

std::unordered_map<const team*, TeamRecord> computeOverallRecords(const std::vector<const game*>& allGames) {
    std::unordered_map<const team*, TeamRecord> recs;
    for (const auto* g : allGames) {
        if (!g || !g->getHome() || !g->getAway()) continue;
        auto& hr = recs[g->getHome()];
        hr.winCredits += outcomeWinCredit(g->getEffectiveHomeOutcome());
        ++hr.games;

        auto& ar = recs[g->getAway()];
        ar.winCredits += outcomeWinCredit(g->getEffectiveAwayOutcome());
        ++ar.games;
    }
    return recs;
}

std::unordered_set<const team*> computeCommonOpponents(const std::vector<team*>& candidates,
                                                       const std::vector<const game*>& allGames) {
    std::unordered_set<const team*> common;
    if (candidates.empty()) return common;

    bool firstTeam = true;
    for (const auto* t : candidates) {
        std::unordered_set<const team*> opps;
        for (const auto* g : allGames) {
            if (!g) continue;
            if (g->getHome() == t && g->getAway()) {
                opps.insert(g->getAway());
            } else if (g->getAway() == t && g->getHome()) {
                opps.insert(g->getHome());
            }
        }
        if (firstTeam) {
            common = std::move(opps);
            firstTeam = false;
        } else {
            for (auto it = common.begin(); it != common.end(); ) {
                if (opps.find(*it) == opps.end()) {
                    it = common.erase(it);
                } else {
                    ++it;
                }
            }
        }
        if (common.empty()) break;
    }

    // Exclude candidates themselves from common opponents
    for (const auto* t : candidates) {
        common.erase(t);
    }
    return common;
}

// Compute NHL odd-game home-drop H2H scores for a tied group.
// Returns std::nullopt if no H2H games exist among the group.
std::optional<std::unordered_map<const team*, double>> evaluateNhlH2h(
    const std::vector<team*>& group,
    const TiebreakerContext& ctx)
{
    std::unordered_set<const team*> groupSet(group.begin(), group.end());

    // Collect H2H games in schedule order
    std::vector<const game*> h2hGames;
    for (const auto* g : ctx.allGames) {
        if (!g) continue;
        if (groupSet.count(g->getHome()) && groupSet.count(g->getAway())) {
            h2hGames.push_back(g);
        }
    }
    if (h2hGames.empty()) return std::nullopt;

    // Count home games per ordered pair (home, away)
    std::map<std::pair<const team*, const team*>, unsigned int> homeCount;
    for (const auto* g : h2hGames) {
        ++homeCount[{g->getHome(), g->getAway()}];
    }

    // For each unordered pair {u, v} with uneven home games, mark the FIRST game
    // hosted by the club with more home games for exclusion.
    std::unordered_set<const game*> excluded;
    for (std::size_t i = 0; i < group.size(); ++i) {
        for (std::size_t j = i + 1; j < group.size(); ++j) {
            const team* u = group[i];
            const team* v = group[j];
            const unsigned int uHome = homeCount[{u, v}];
            const unsigned int vHome = homeCount[{v, u}];
            if (uHome == vHome) continue;

            const team* extraHost = (uHome > vHome) ? u : v;
            const team* visitor = (uHome > vHome) ? v : u;
            for (const auto* g : h2hGames) {
                if (g->getHome() == extraHost && g->getAway() == visitor) {
                    excluded.insert(g);
                    break;
                }
            }
        }
    }

    std::unordered_map<const team*, unsigned int> pts;
    std::unordered_map<const team*, unsigned int> gp;
    for (const auto* t : group) {
        pts[t] = 0;
        gp[t] = 0;
    }

    unsigned int totalIncluded = 0;
    for (const auto* g : h2hGames) {
        if (excluded.count(g)) continue;
        ++totalIncluded;
        pts[g->getHome()] += ctx.config.outcomePoints[static_cast<std::size_t>(g->getEffectiveHomeOutcome())];
        ++gp[g->getHome()];
        pts[g->getAway()] += ctx.config.outcomePoints[static_cast<std::size_t>(g->getEffectiveAwayOutcome())];
        ++gp[g->getAway()];
    }

    if (totalIncluded == 0) return std::nullopt;

    const unsigned int maxPpg = std::max(1u, ctx.config.maxPointsPerGame());
    std::unordered_map<const team*, double> scores;
    for (const auto* t : group) {
        scores[t] = (gp[t] > 0)
            ? static_cast<double>(pts[t]) / static_cast<double>(gp[t] * maxPpg)
            : 0.0;
    }
    return scores;
}

// Evaluate a single tiebreaker rule over `candidates`, returning higher-is-better scores,
// or std::nullopt if the rule is not applicable (e.g., 0 common games, < 4 min common games, etc.).
std::optional<std::unordered_map<const team*, double>> evaluateRule(
    TiebreakerRule rule,
    const std::vector<team*>& candidates,
    const TiebreakerContext& ctx,
    const std::unordered_map<const team*, TeamRecord>& overallRecords)
{
    std::unordered_map<const team*, double> scores;

    switch (rule) {
    case TiebreakerRule::HeadToHead: {
        if (ctx.config.twoTeamOnlyH2h && candidates.size() != 2) {
            return std::nullopt;
        }
        std::unordered_set<const team*> candSet(candidates.begin(), candidates.end());
        std::unordered_map<const team*, double> num;
        std::unordered_map<const team*, unsigned int> gp;
        for (const auto* t : candidates) {
            num[t] = 0.0;
            gp[t] = 0;
        }

        unsigned int totalGames = 0;
        const bool useWinPct = (ctx.config.multiTeamMode == MultiTeamTieMode::NflEliminateAndRestart) ||
                               (ctx.config.primaryKey == StandingsPrimaryKey::PointsPct);

        for (const auto* g : ctx.allGames) {
            if (!g) continue;
            if (candSet.count(g->getHome()) && candSet.count(g->getAway())) {
                ++totalGames;
                if (useWinPct) {
                    num[g->getHome()] += outcomeWinCredit(g->getEffectiveHomeOutcome());
                    num[g->getAway()] += outcomeWinCredit(g->getEffectiveAwayOutcome());
                } else {
                    num[g->getHome()] += static_cast<double>(
                        ctx.config.outcomePoints[static_cast<std::size_t>(g->getEffectiveHomeOutcome())]);
                    num[g->getAway()] += static_cast<double>(
                        ctx.config.outcomePoints[static_cast<std::size_t>(g->getEffectiveAwayOutcome())]);
                }
                ++gp[g->getHome()];
                ++gp[g->getAway()];
            }
        }
        if (totalGames == 0) return std::nullopt;

        for (const auto* t : candidates) {
            if (useWinPct) {
                scores[t] = (gp[t] > 0) ? (num[t] / static_cast<double>(gp[t])) : 0.0;
            } else {
                scores[t] = num[t];
            }
        }
        return scores;
    }

    case TiebreakerRule::HeadToHeadNhl:
        return evaluateNhlH2h(candidates, ctx);

    case TiebreakerRule::PointsPct: {
        for (const auto* t : candidates) {
            scores[t] = teamPointsPct(t, ctx.config);
        }
        return scores;
    }

    case TiebreakerRule::RegulationWins: {
        for (const auto* t : candidates) {
            scores[t] = static_cast<double>(t->getTotalOutcomeCount(Outcome::RegWin));
        }
        return scores;
    }

    case TiebreakerRule::RegulationAndOtWins: {
        for (const auto* t : candidates) {
            scores[t] = static_cast<double>(
                t->getTotalOutcomeCount(Outcome::RegWin) + t->getTotalOutcomeCount(Outcome::OtWin));
        }
        return scores;
    }

    case TiebreakerRule::TotalWins: {
        for (const auto* t : candidates) {
            scores[t] = static_cast<double>(
                t->getTotalOutcomeCount(Outcome::RegWin) +
                t->getTotalOutcomeCount(Outcome::OtWin) +
                t->getTotalOutcomeCount(Outcome::SoWin));
        }
        return scores;
    }

    case TiebreakerRule::DivisionWinPct: {
        unsigned int anyGames = 0;
        for (const auto* t : candidates) {
            double credits = 0.0;
            unsigned int gp = 0;
            const division* div = t->getDivision();
            if (div) {
                for (const auto* g : ctx.allGames) {
                    if (!g) continue;
                    if (g->getHome() == t && g->getAway() && g->getAway()->getDivision() == div) {
                        credits += outcomeWinCredit(g->getEffectiveHomeOutcome());
                        ++gp;
                    } else if (g->getAway() == t && g->getHome() && g->getHome()->getDivision() == div) {
                        credits += outcomeWinCredit(g->getEffectiveAwayOutcome());
                        ++gp;
                    }
                }
            }
            anyGames += gp;
            scores[t] = (gp > 0) ? (credits / static_cast<double>(gp)) : 0.0;
        }
        if (anyGames == 0) return std::nullopt;
        return scores;
    }

    case TiebreakerRule::ConferenceWinPct: {
        unsigned int anyGames = 0;
        for (const auto* t : candidates) {
            double credits = 0.0;
            unsigned int gp = 0;
            const conference* conf = t->getConference();
            if (conf) {
                for (const auto* g : ctx.allGames) {
                    if (!g) continue;
                    if (g->getHome() == t && g->getAway() && g->getAway()->getConference() == conf) {
                        credits += outcomeWinCredit(g->getEffectiveHomeOutcome());
                        ++gp;
                    } else if (g->getAway() == t && g->getHome() && g->getHome()->getConference() == conf) {
                        credits += outcomeWinCredit(g->getEffectiveAwayOutcome());
                        ++gp;
                    }
                }
            }
            anyGames += gp;
            scores[t] = (gp > 0) ? (credits / static_cast<double>(gp)) : 0.0;
        }
        if (anyGames == 0) return std::nullopt;
        return scores;
    }

    case TiebreakerRule::CommonGamesWinPct:
    case TiebreakerRule::CommonGamesWinPctMin4: {
        const auto commonOpps = computeCommonOpponents(candidates, ctx.allGames);
        if (commonOpps.empty()) return std::nullopt;

        const unsigned int minGamesReq = (rule == TiebreakerRule::CommonGamesWinPctMin4) ? 4u : 1u;
        for (const auto* t : candidates) {
            double credits = 0.0;
            unsigned int gp = 0;
            for (const auto* g : ctx.allGames) {
                if (!g) continue;
                if (g->getHome() == t && commonOpps.count(g->getAway())) {
                    credits += outcomeWinCredit(g->getEffectiveHomeOutcome());
                    ++gp;
                } else if (g->getAway() == t && commonOpps.count(g->getHome())) {
                    credits += outcomeWinCredit(g->getEffectiveAwayOutcome());
                    ++gp;
                }
            }
            if (gp < minGamesReq) {
                return std::nullopt;
            }
            scores[t] = credits / static_cast<double>(gp);
        }
        return scores;
    }

    case TiebreakerRule::StrengthOfVictory: {
        unsigned int anyGames = 0;
        for (const auto* t : candidates) {
            double oppCredits = 0.0;
            unsigned int oppGames = 0;
            for (const auto* g : ctx.allGames) {
                if (!g) continue;
                const team* defeated = nullptr;
                if (g->getHome() == t && isWinOutcome(g->getEffectiveHomeOutcome())) {
                    defeated = g->getAway();
                } else if (g->getAway() == t && isWinOutcome(g->getEffectiveAwayOutcome())) {
                    defeated = g->getHome();
                }
                if (defeated) {
                    auto it = overallRecords.find(defeated);
                    if (it != overallRecords.end()) {
                        oppCredits += it->second.winCredits;
                        oppGames += it->second.games;
                    }
                }
            }
            anyGames += oppGames;
            scores[t] = (oppGames > 0) ? (oppCredits / static_cast<double>(oppGames)) : 0.0;
        }
        if (anyGames == 0) return std::nullopt;
        return scores;
    }

    case TiebreakerRule::StrengthOfSchedule: {
        unsigned int anyGames = 0;
        for (const auto* t : candidates) {
            double oppCredits = 0.0;
            unsigned int oppGames = 0;
            for (const auto* g : ctx.allGames) {
                if (!g) continue;
                const team* opp = nullptr;
                if (g->getHome() == t) opp = g->getAway();
                else if (g->getAway() == t) opp = g->getHome();
                if (opp) {
                    auto it = overallRecords.find(opp);
                    if (it != overallRecords.end()) {
                        oppCredits += it->second.winCredits;
                        oppGames += it->second.games;
                    }
                }
            }
            anyGames += oppGames;
            scores[t] = (oppGames > 0) ? (oppCredits / static_cast<double>(oppGames)) : 0.0;
        }
        if (anyGames == 0) return std::nullopt;
        return scores;
    }

    case TiebreakerRule::CombinedPfPaConfRank:
    case TiebreakerRule::CombinedPfPaLeagueRank: {
        std::vector<const team*> pool;
        if (rule == TiebreakerRule::CombinedPfPaConfRank) {
            const conference* conf = candidates.front()->getConference();
            if (!conf) return std::nullopt;
            for (const auto* t : candidates) {
                if (t->getConference() != conf) return std::nullopt;
            }
            for (const auto* u : ctx.allTeams) {
                if (u && u->getConference() == conf) pool.push_back(u);
            }
        } else {
            for (const auto* u : ctx.allTeams) {
                if (u) pool.push_back(u);
            }
        }
        if (pool.empty()) return std::nullopt;

        for (const auto* t : candidates) {
            const unsigned int tPf = t->getPointsFor() + t->getProjectedPointsFor();
            const unsigned int tPa = t->getPointsAgainst() + t->getProjectedPointsAgainst();
            unsigned int pfRank = 1;
            unsigned int paRank = 1;
            for (const auto* u : pool) {
                const unsigned int uPf = u->getPointsFor() + u->getProjectedPointsFor();
                const unsigned int uPa = u->getPointsAgainst() + u->getProjectedPointsAgainst();
                if (uPf > tPf) ++pfRank;
                if (uPa < tPa) ++paRank;
            }
            // Lower combined rank is better -> negate so higher score wins
            scores[t] = -static_cast<double>(pfRank + paRank);
        }
        return scores;
    }

    case TiebreakerRule::NetPointsCommon: {
        const auto commonOpps = computeCommonOpponents(candidates, ctx.allGames);
        if (commonOpps.empty()) return std::nullopt;

        for (const auto* t : candidates) {
            int net = 0;
            for (const auto* g : ctx.allGames) {
                if (!g) continue;
                if (g->getHome() == t && commonOpps.count(g->getAway())) {
                    net += static_cast<int>(g->getEffectiveHomePoints()) - static_cast<int>(g->getEffectiveAwayPoints());
                } else if (g->getAway() == t && commonOpps.count(g->getHome())) {
                    net += static_cast<int>(g->getEffectiveAwayPoints()) - static_cast<int>(g->getEffectiveHomePoints());
                }
            }
            scores[t] = static_cast<double>(net);
        }
        return scores;
    }

    case TiebreakerRule::NetPointsConference: {
        unsigned int anyGames = 0;
        for (const auto* t : candidates) {
            int net = 0;
            const conference* conf = t->getConference();
            if (conf) {
                for (const auto* g : ctx.allGames) {
                    if (!g) continue;
                    if (g->getHome() == t && g->getAway() && g->getAway()->getConference() == conf) {
                        net += static_cast<int>(g->getEffectiveHomePoints()) - static_cast<int>(g->getEffectiveAwayPoints());
                        ++anyGames;
                    } else if (g->getAway() == t && g->getHome() && g->getHome()->getConference() == conf) {
                        net += static_cast<int>(g->getEffectiveAwayPoints()) - static_cast<int>(g->getEffectiveHomePoints());
                        ++anyGames;
                    }
                }
            }
            scores[t] = static_cast<double>(net);
        }
        if (anyGames == 0) return std::nullopt;
        return scores;
    }

    case TiebreakerRule::GoalDiff:
    case TiebreakerRule::NetPoints: {
        for (const auto* t : candidates) {
            const int diff = static_cast<int>(t->getPointsFor() + t->getProjectedPointsFor()) -
                             static_cast<int>(t->getPointsAgainst() + t->getProjectedPointsAgainst());
            scores[t] = static_cast<double>(diff);
        }
        return scores;
    }

    case TiebreakerRule::GoalsFor: {
        for (const auto* t : candidates) {
            scores[t] = static_cast<double>(t->getPointsFor() + t->getProjectedPointsFor());
        }
        return scores;
    }

    case TiebreakerRule::GoalsAgainst: {
        // Fewer points/goals allowed is better -> negate so higher score wins
        for (const auto* t : candidates) {
            scores[t] = -static_cast<double>(t->getPointsAgainst() + t->getProjectedPointsAgainst());
        }
        return scores;
    }

    case TiebreakerRule::NetTouchdowns: {
        for (const auto* t : candidates) {
            const int diff = static_cast<int>(t->getTouchdownsFor() + t->getProjectedTouchdownsFor()) -
                             static_cast<int>(t->getTouchdownsAgainst() + t->getProjectedTouchdownsAgainst());
            scores[t] = static_cast<double>(diff);
        }
        return scores;
    }

    case TiebreakerRule::Shutouts: {
        for (const auto* t : candidates) {
            scores[t] = static_cast<double>(t->getRealShutouts() + t->getProjectedShutouts());
        }
        return scores;
    }

    case TiebreakerRule::GdPlusShutouts: {
        for (const auto* t : candidates) {
            const int gd = static_cast<int>(t->getPointsFor() + t->getProjectedPointsFor()) -
                           static_cast<int>(t->getPointsAgainst() + t->getProjectedPointsAgainst());
            scores[t] = static_cast<double>(gd + static_cast<int>(t->getRealShutouts() + t->getProjectedShutouts()));
        }
        return scores;
    }
    }

    return std::nullopt;
}

team* pickSingleByFallback(const std::vector<team*>& candidates, const TiebreakerContext& ctx) {
    if (candidates.size() == 1) return candidates.front();
    if (ctx.config.finalFallback == FinalFallback::CoinFlip) {
        std::uniform_int_distribution<std::size_t> dist(0, candidates.size() - 1);
        return candidates[dist(ctx.gen)];
    }
    team* best = candidates.front();
    for (std::size_t i = 1; i < candidates.size(); ++i) {
        std::cerr << "Resorted to deterministic fallback between " << best->getName()
                  << " and " << candidates[i]->getName() << std::endl;
        if (candidates[i]->getName() < best->getName()) {
            best = candidates[i];
        }
    }
    return best;
}

// NFL 3+ team Wild-Card Head-to-Head sweep check:
// Returns a reduced candidate list if one club swept all others (size 1) or
// one or more clubs lost to all others (eliminated); std::nullopt if no sweep occurred.
std::optional<std::vector<team*>> checkNflWildcardH2hSweep(
    const std::vector<team*>& candidates,
    const std::vector<const game*>& allGames)
{
    if (candidates.size() < 3) return std::nullopt;

    auto beatOpponent = [&](const team* a, const team* b) -> int {
        // Returns +1 if a won all games vs b (and played >= 1), -1 if a lost all games vs b (and played >= 1), 0 otherwise
        unsigned int wins = 0;
        unsigned int losses = 0;
        unsigned int games = 0;
        for (const auto* g : allGames) {
            if (!g) continue;
            if (g->getHome() == a && g->getAway() == b) {
                ++games;
                if (isWinOutcome(g->getEffectiveHomeOutcome())) ++wins;
                else if (isWinOutcome(g->getEffectiveAwayOutcome())) ++losses;
            } else if (g->getAway() == a && g->getHome() == b) {
                ++games;
                if (isWinOutcome(g->getEffectiveAwayOutcome())) ++wins;
                else if (isWinOutcome(g->getEffectiveHomeOutcome())) ++losses;
            }
        }
        if (games == 0) return 0;
        if (wins == games) return 1;
        if (losses == games) return -1;
        return 0;
    };

    // Check if any team swept all other candidates
    for (auto* t : candidates) {
        bool sweptAll = true;
        for (auto* other : candidates) {
            if (other == t) continue;
            if (beatOpponent(t, other) != 1) {
                sweptAll = false;
                break;
            }
        }
        if (sweptAll) {
            return std::vector<team*>{t};
        }
    }

    // Check if any team was swept by all other candidates
    std::vector<team*> survivors;
    for (auto* t : candidates) {
        bool lostToAll = true;
        for (auto* other : candidates) {
            if (other == t) continue;
            if (beatOpponent(t, other) != -1) {
                lostToAll = false;
                break;
            }
        }
        if (!lostToAll) {
            survivors.push_back(t);
        }
    }

    if (!survivors.empty() && survivors.size() < candidates.size()) {
        return survivors;
    }

    return std::nullopt;
}

team* selectTopNflTeam(std::vector<team*> candidates,
                       const TiebreakerContext& ctx,
                       const std::unordered_map<const team*, TeamRecord>& overallRecords,
                       bool isWildcard)
{
    if (candidates.size() == 1) return candidates.front();

    // Official NFL Wild-Card rule: if 2+ clubs in a wild-card tie belong to the same division,
    // first reduce each division to its single highest-ranked club via division tiebreakers.
    if (isWildcard) {
        std::map<const division*, std::vector<team*>> byDiv;
        std::vector<team*> noDiv;
        bool hasMultiFromSameDiv = false;
        for (auto* t : candidates) {
            if (t->getDivision()) {
                auto& vec = byDiv[t->getDivision()];
                vec.push_back(t);
                if (vec.size() > 1) hasMultiFromSameDiv = true;
            } else {
                noDiv.push_back(t);
            }
        }
        if (hasMultiFromSameDiv) {
            std::vector<team*> reduced = std::move(noDiv);
            for (auto& [divPtr, divGroup] : byDiv) {
                if (divGroup.size() == 1) {
                    reduced.push_back(divGroup.front());
                } else {
                    reduced.push_back(selectTopNflTeam(std::move(divGroup), ctx, overallRecords, false));
                }
            }
            candidates = std::move(reduced);
            if (candidates.size() == 1) return candidates.front();
        }
    }

    const auto& rules = (isWildcard && !ctx.config.wildcardTiebreakers.empty())
        ? ctx.config.wildcardTiebreakers
        : ctx.config.tiebreakers;

    while (candidates.size() > 1) {
        bool reduced = false;
        for (const auto rule : rules) {
            if (isWildcard && candidates.size() >= 3 && rule == TiebreakerRule::HeadToHead) {
                auto sweepResult = checkNflWildcardH2hSweep(candidates, ctx.allGames);
                if (sweepResult.has_value()) {
                    candidates = std::move(*sweepResult);
                    reduced = true;
                    break; // restart from step 1 on reduced set
                }
                continue;
            }

            auto scoreMap = evaluateRule(rule, candidates, ctx, overallRecords);
            if (!scoreMap.has_value()) continue;

            double maxVal = -std::numeric_limits<double>::infinity();
            for (const auto* t : candidates) {
                maxVal = std::max(maxVal, (*scoreMap)[t]);
            }

            std::vector<team*> top;
            for (auto* t : candidates) {
                if ((*scoreMap)[t] >= maxVal - kEps) {
                    top.push_back(t);
                }
            }

            if (top.size() < candidates.size()) {
                candidates = std::move(top);
                reduced = true;
                break; // NFL eliminate-and-restart: revert to step 1!
            }
        }

        if (!reduced) {
            return pickSingleByFallback(candidates, ctx);
        }
    }

    return candidates.front();
}

void breakTiesNfl(std::vector<team*>::iterator first,
                  std::vector<team*>::iterator last,
                  const TiebreakerContext& ctx,
                  bool isWildcard)
{
    std::vector<team*> remaining(first, last);
    std::vector<team*> ordered;
    ordered.reserve(remaining.size());

    const auto overallRecords = computeOverallRecords(ctx.allGames);

    while (remaining.size() > 1) {
        team* winner = selectTopNflTeam(remaining, ctx, overallRecords, isWildcard);
        ordered.push_back(winner);
        auto it = std::find(remaining.begin(), remaining.end(), winner);
        if (it != remaining.end()) {
            remaining.erase(it);
        }
    }
    if (!remaining.empty()) {
        ordered.push_back(remaining.front());
    }

    std::copy(ordered.begin(), ordered.end(), first);
}

void breakTiesSimultaneous(std::vector<team*>::iterator first,
                           std::vector<team*>::iterator last,
                           const TiebreakerContext& ctx,
                           bool isWildcard)
{
    std::vector<team*> group(first, last);
    const auto& rules = (isWildcard && !ctx.config.wildcardTiebreakers.empty())
        ? ctx.config.wildcardTiebreakers
        : ctx.config.tiebreakers;

    const auto overallRecords = computeOverallRecords(ctx.allGames);

    // Pre-compute score maps for each rule in `rules`
    std::vector<std::optional<std::unordered_map<const team*, double>>> ruleScores;
    ruleScores.reserve(rules.size());
    for (const auto rule : rules) {
        ruleScores.push_back(evaluateRule(rule, group, ctx, overallRecords));
    }

    std::unordered_map<const team*, std::uint32_t> coinKeys;
    if (ctx.config.finalFallback == FinalFallback::CoinFlip) {
        for (const auto* t : group) {
            coinKeys[t] = ctx.gen();
        }
    }

    auto compare = [&](team* A, team* B) -> bool {
        for (std::size_t idx = 0; idx < ruleScores.size(); ++idx) {
            if (!ruleScores[idx].has_value()) continue;
            const double aVal = (*ruleScores[idx])[A];
            const double bVal = (*ruleScores[idx])[B];
            if (std::abs(aVal - bVal) > kEps) {
                return aVal > bVal;
            }
        }

        if (ctx.config.finalFallback == FinalFallback::CoinFlip) {
            if (coinKeys[A] != coinKeys[B]) return coinKeys[A] > coinKeys[B];
            return A->getName() < B->getName();
        }

        if (A != B) {
            std::cerr << "Resorted to deterministic fallback between "
                      << A->getName() << " and " << B->getName() << std::endl;
        }
        return A->getName() < B->getName();
    };

    std::stable_sort(first, last, compare);
}

} // namespace

void breakTies(std::vector<team*>::iterator first,
               std::vector<team*>::iterator last,
               const TiebreakerContext& ctx,
               bool isWildcard)
{
    if (std::distance(first, last) <= 1) return;

    if (ctx.config.multiTeamMode == MultiTeamTieMode::NflEliminateAndRestart) {
        breakTiesNfl(first, last, ctx, isWildcard);
    } else {
        breakTiesSimultaneous(first, last, ctx, isWildcard);
    }
}

} // namespace SIMULATOR
