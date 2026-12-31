#include "../playoffs.h"
#include "../conference.h"
#include "../division.h"
#include "../game.h"
#include "../team.h"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace SIMULATOR {

namespace {

std::size_t nextPowerOfTwo(std::size_t n) {
    if (n <= 1) return 1;
    std::size_t p = 1;
    while (p < n) p <<= 1;
    return p;
}

unsigned int log2Pow2(std::size_t p) {
    unsigned int r = 0;
    while (p > 1) {
        p >>= 1;
        ++r;
    }
    return r;
}

unsigned int countBracketQualifiers(const PlayoffConfig& pc,
                                    std::size_t poolSize,
                                    const std::vector<division*>& divs) {
    if (poolSize == 0) return 0;

    if (pc.qualifiersPerDivision > 0 && !divs.empty()) {
        unsigned int total = 0;
        for (const auto* d : divs) {
            if (!d) continue;
            const auto divSz = static_cast<unsigned int>(d->getDivisionTeams().size());
            total += std::min(pc.qualifiersPerDivision, divSz);
        }
        const unsigned int remaining = (poolSize > total) ? static_cast<unsigned int>(poolSize - total) : 0u;
        total += std::min(pc.wildcardsPerConference, remaining);
        return std::min(total, static_cast<unsigned int>(poolSize));
    }

    const unsigned int requested = (pc.totalQualifiersPerConference > 0)
        ? pc.totalQualifiersPerConference
        : pc.wildcardsPerConference;
    return std::min(requested, static_cast<unsigned int>(poolSize));
}

std::vector<team*> selectBracketSeeds(const PlayoffContext& ctx,
                                      const std::vector<team*>& poolTeams,
                                      const std::vector<division*>& poolDivs) {
    const auto& pc = ctx.config.playoffs;
    std::vector<team*> seeds;
    if (poolTeams.empty()) return seeds;

    if (pc.qualifiersPerDivision > 0 && !poolDivs.empty()) {
        std::vector<team*> divWinners;
        std::vector<team*> otherDivQualifiers;
        std::unordered_set<const team*> qualifiedSet;

        for (auto* d : poolDivs) {
            if (!d) continue;
            auto divTeams = d->getDivisionTeams();
            if (divTeams.empty()) continue;
            ctx.sortGroup(divTeams, false);
            const std::size_t take = std::min<std::size_t>(pc.qualifiersPerDivision, divTeams.size());
            for (std::size_t i = 0; i < take; ++i) {
                if (i == 0) divWinners.push_back(divTeams[i]);
                else otherDivQualifiers.push_back(divTeams[i]);
                qualifiedSet.insert(divTeams[i]);
            }
        }

        std::vector<team*> nonQualified;
        for (auto* t : poolTeams) {
            if (t && qualifiedSet.find(t) == qualifiedSet.end()) {
                nonQualified.push_back(t);
            }
        }
        ctx.sortGroup(nonQualified, true);
        const std::size_t wcTake = std::min<std::size_t>(pc.wildcardsPerConference, nonQualified.size());
        std::vector<team*> wildcards(nonQualified.begin(),
                                     nonQualified.begin() + static_cast<std::ptrdiff_t>(wcTake));

        if (pc.divisionWinnersTopSeeds) {
            ctx.sortGroup(divWinners, true);
            ctx.sortGroup(otherDivQualifiers, true);
            seeds.insert(seeds.end(), divWinners.begin(), divWinners.end());
            seeds.insert(seeds.end(), otherDivQualifiers.begin(), otherDivQualifiers.end());
            seeds.insert(seeds.end(), wildcards.begin(), wildcards.end());
        } else {
            seeds.insert(seeds.end(), divWinners.begin(), divWinners.end());
            seeds.insert(seeds.end(), otherDivQualifiers.begin(), otherDivQualifiers.end());
            seeds.insert(seeds.end(), wildcards.begin(), wildcards.end());
            ctx.sortGroup(seeds, true);
        }
        return seeds;
    }

    const unsigned int target = (pc.totalQualifiersPerConference > 0)
        ? pc.totalQualifiersPerConference
        : pc.wildcardsPerConference;
    if (target == 0) return seeds;

    std::vector<team*> ranked = poolTeams;
    ctx.sortGroup(ranked, true);
    const std::size_t take = std::min<std::size_t>(target, ranked.size());
    seeds.assign(ranked.begin(), ranked.begin() + static_cast<std::ptrdiff_t>(take));
    return seeds;
}

team* simulateSeries(team* higherSeed,
                     team* lowerSeed,
                     std::size_t roundIdx,
                     bool isFinalRound,
                     const PlayoffContext& ctx,
                     std::vector<bool>& consumedPostseason) {
    if (!higherSeed) return lowerSeed;
    if (!lowerSeed) return higherSeed;

    const unsigned int bestOf = std::max(1u, ctx.config.playoffs.bestOfForRound(roundIdx));
    const unsigned int winsNeeded = (bestOf + 1u) / 2u;
    const std::string pattern = ctx.config.playoffs.homePatternForRound(roundIdx, bestOf, isFinalRound);

    unsigned int winsHigher = 0;
    unsigned int winsLower = 0;

    // Advance series state using already-played Postseason games between these two clubs
    for (std::size_t i = 0; i < ctx.playedPostseasonGames.size(); ++i) {
        if (winsHigher >= winsNeeded || winsLower >= winsNeeded) break;
        if (consumedPostseason[i]) continue;

        const game* g = ctx.playedPostseasonGames[i];
        if (!g) continue;
        const bool matchDirect = (g->getHome() == higherSeed && g->getAway() == lowerSeed);
        const bool matchFlipped = (g->getHome() == lowerSeed && g->getAway() == higherSeed);
        if (!matchDirect && !matchFlipped) continue;

        consumedPostseason[i] = true;
        const Outcome hOut = g->getEffectiveHomeOutcome();
        const bool homeWon = (hOut == Outcome::RegWin || hOut == Outcome::OtWin || hOut == Outcome::SoWin) ||
                             (g->getEffectiveHomePoints() > g->getEffectiveAwayPoints());
        if (matchDirect) {
            if (homeWon) ++winsHigher;
            else ++winsLower;
        } else {
            if (homeWon) ++winsLower;
            else ++winsHigher;
        }
    }

    while (winsHigher < winsNeeded && winsLower < winsNeeded) {
        const std::size_t gameIdx = static_cast<std::size_t>(winsHigher + winsLower);
        const char slot = (gameIdx < pattern.size()) ? pattern[gameIdx] : 'H';

        team* winner = nullptr;
        if (slot == 'N') {
            winner = ctx.simulatePlayoffGame(higherSeed, lowerSeed, true);
        } else if (slot == 'A') {
            winner = ctx.simulatePlayoffGame(lowerSeed, higherSeed, false);
        } else {
            winner = ctx.simulatePlayoffGame(higherSeed, lowerSeed, false);
        }

        if (winner == higherSeed) ++winsHigher;
        else ++winsLower;
    }

    return (winsHigher >= winsNeeded) ? higherSeed : lowerSeed;
}

struct SeededTeam {
    team* ptr = nullptr;
    unsigned int seed = 0; // 1-based original seed
};

team* simulateBracket(const std::vector<team*>& seeds,
                      std::size_t startRoundIdx,
                      bool finalIsLeagueChampionship,
                      const PlayoffContext& ctx,
                      std::vector<bool>& consumedPostseason) {
    if (seeds.empty()) return nullptr;

    // Record berths, seeds, and Round 1 appearances
    for (std::size_t i = 0; i < seeds.size(); ++i) {
        seeds[i]->incrementPlayoffBerth();
        seeds[i]->incrementSeedBucket(static_cast<unsigned int>(i));
        seeds[i]->incrementRoundReached(static_cast<unsigned int>(startRoundIdx));
    }

    if (seeds.size() == 1) {
        return seeds.front();
    }

    const std::size_t pow2 = nextPowerOfTwo(seeds.size());
    const unsigned int bracketRounds = log2Pow2(pow2);

    if (ctx.config.playoffs.reseedEachRound) {
        std::vector<SeededTeam> active;
        active.reserve(seeds.size());
        for (std::size_t i = 0; i < seeds.size(); ++i) {
            active.push_back({seeds[i], static_cast<unsigned int>(i + 1)});
        }

        const std::size_t numByes = pow2 - seeds.size();
        for (unsigned int r = 0; r < bracketRounds; ++r) {
            const std::size_t roundIdx = startRoundIdx + r;
            const bool isFinal = finalIsLeagueChampionship && (r + 1 == bracketRounds);

            if (r > 0) {
                for (const auto& st : active) {
                    st.ptr->incrementRoundReached(static_cast<unsigned int>(roundIdx));
                }
            }

            std::vector<SeededTeam> nextRound;
            std::size_t pairStart = 0;
            if (r == 0 && numByes > 0) {
                for (std::size_t b = 0; b < numByes; ++b) {
                    nextRound.push_back(active[b]);
                }
                pairStart = numByes;
            }

            const std::size_t numPlay = active.size() - pairStart;
            const std::size_t numSeries = numPlay / 2;
            for (std::size_t i = 0; i < numSeries; ++i) {
                const auto& high = active[pairStart + i];
                const auto& low = active[active.size() - 1 - i];
                team* winner = simulateSeries(high.ptr, low.ptr, roundIdx, isFinal, ctx, consumedPostseason);
                nextRound.push_back((winner == high.ptr) ? high : low);
            }

            std::sort(nextRound.begin(), nextRound.end(),
                      [](const SeededTeam& a, const SeededTeam& b) { return a.seed < b.seed; });
            active = std::move(nextRound);
        }

        return active.empty() ? nullptr : active.front().ptr;
    }

    // Fixed bracket using standard tournament seeding order (with BYEs for slots >= seeds.size())
    const auto order = buildStandardBracketOrder(pow2);
    std::vector<SeededTeam> slots(pow2);
    for (std::size_t i = 0; i < pow2; ++i) {
        const std::size_t seedIdx = order[i];
        if (seedIdx < seeds.size()) {
            slots[i] = {seeds[seedIdx], static_cast<unsigned int>(seedIdx + 1)};
        } else {
            slots[i] = {nullptr, static_cast<unsigned int>(pow2 + 1)};
        }
    }

    for (unsigned int r = 0; r < bracketRounds; ++r) {
        const std::size_t roundIdx = startRoundIdx + r;
        const bool isFinal = finalIsLeagueChampionship && (r + 1 == bracketRounds);

        if (r > 0) {
            for (const auto& st : slots) {
                if (st.ptr) st.ptr->incrementRoundReached(static_cast<unsigned int>(roundIdx));
            }
        }

        std::vector<SeededTeam> nextSlots;
        nextSlots.reserve(slots.size() / 2);
        for (std::size_t i = 0; i + 1 < slots.size(); i += 2) {
            const auto& a = slots[i];
            const auto& b = slots[i + 1];
            if (!a.ptr) {
                nextSlots.push_back(b);
            } else if (!b.ptr) {
                nextSlots.push_back(a);
            } else {
                const auto& high = (a.seed <= b.seed) ? a : b;
                const auto& low = (a.seed <= b.seed) ? b : a;
                team* winner = simulateSeries(high.ptr, low.ptr, roundIdx, isFinal, ctx, consumedPostseason);
                nextSlots.push_back((winner == high.ptr) ? high : low);
            }
        }
        slots = std::move(nextSlots);
    }

    return slots.empty() ? nullptr : slots.front().ptr;
}

} // namespace

std::vector<std::size_t> buildStandardBracketOrder(std::size_t pow2Size) {
    if (pow2Size <= 1) return {0};
    std::vector<std::size_t> order = {0, 1};
    while (order.size() < pow2Size) {
        const std::size_t nextSize = order.size() * 2;
        std::vector<std::size_t> expanded;
        expanded.reserve(nextSize);
        for (std::size_t s : order) {
            expanded.push_back(s);
            expanded.push_back(nextSize - 1 - s);
        }
        order = std::move(expanded);
    }
    return order;
}

PlayoffStructure computePlayoffStructure(const LeagueConfig& config,
                                         const std::vector<team*>& allTeams,
                                         const std::vector<std::unique_ptr<conference>>& conferences,
                                         const std::vector<std::unique_ptr<division>>& divisions) {
    PlayoffStructure st;
    if (!config.playoffs.enabled || allTeams.empty()) {
        return st;
    }

    st.multiConference = (conferences.size() >= 2);
    if (st.multiConference) {
        unsigned int maxQ = 0;
        for (const auto& c : conferences) {
            if (!c) continue;
            auto cTeams = c->getConferenceTeams();
            unsigned int q = countBracketQualifiers(config.playoffs, cTeams.size(), c->getDivisions());
            maxQ = std::max(maxQ, q);
        }
        st.maxSeedsPerBracket = maxQ;
        st.conferenceRounds = (maxQ > 1) ? log2Pow2(nextPowerOfTwo(maxQ)) : 0u;
        const unsigned int interConfRounds = log2Pow2(nextPowerOfTwo(conferences.size()));
        st.totalRounds = st.conferenceRounds + interConfRounds;
    } else {
        std::vector<division*> rawDivs;
        rawDivs.reserve(divisions.size());
        for (const auto& d : divisions) rawDivs.push_back(d.get());
        unsigned int q = countBracketQualifiers(config.playoffs, allTeams.size(), rawDivs);
        st.maxSeedsPerBracket = q;
        st.conferenceRounds = (q > 1) ? log2Pow2(nextPowerOfTwo(q)) : 0u;
        st.totalRounds = st.conferenceRounds;
    }

    st.roundLabels.clear();
    for (unsigned int r = 0; r < st.totalRounds; ++r) {
        if (r + 1 == st.totalRounds) {
            st.roundLabels.push_back("Finals");
        } else if (st.multiConference && r + 2 == st.totalRounds) {
            st.roundLabels.push_back("ConfFinals");
        } else {
            st.roundLabels.push_back("Round" + std::to_string(r + 1));
        }
    }

    return st;
}

team* simulatePostseason(const PlayoffContext& ctx, const PlayoffStructure& structure) {
    if (!ctx.config.playoffs.enabled || structure.maxSeedsPerBracket == 0) {
        return nullptr;
    }

    std::vector<bool> consumedPostseason(ctx.playedPostseasonGames.size(), false);

    if (!structure.multiConference) {
        std::vector<division*> rawDivs;
        rawDivs.reserve(ctx.divisions.size());
        for (const auto& d : ctx.divisions) rawDivs.push_back(d.get());
        auto seeds = selectBracketSeeds(ctx, ctx.sortedTeams, rawDivs);
        team* champ = simulateBracket(seeds, 0, true, ctx, consumedPostseason);
        if (champ) champ->incrementChampionships();
        return champ;
    }

    // Multi-conference playoffs: simulate each conference bracket, then championship round(s)
    std::vector<team*> confChamps;
    confChamps.reserve(ctx.conferences.size());
    for (const auto& conf : ctx.conferences) {
        if (!conf) continue;
        auto confTeams = conf->getConferenceTeams();
        auto seeds = selectBracketSeeds(ctx, confTeams, conf->getDivisions());
        team* confChamp = simulateBracket(seeds, 0, false, ctx, consumedPostseason);
        if (confChamp) confChamps.push_back(confChamp);
    }

    if (confChamps.empty()) return nullptr;

    // Order conference champions by overall regular-season standings (for Finals home-ice/field)
    std::unordered_map<const team*, std::size_t> overallRank;
    for (std::size_t i = 0; i < ctx.sortedTeams.size(); ++i) {
        overallRank[ctx.sortedTeams[i]] = i;
    }

    std::vector<team*> current = std::move(confChamps);
    std::size_t roundIdx = structure.conferenceRounds;
    while (current.size() > 1) {
        const bool isFinal = (current.size() <= 2);
        for (auto* t : current) {
            t->incrementRoundReached(static_cast<unsigned int>(roundIdx));
        }

        std::vector<team*> next;
        for (std::size_t i = 0; i < current.size(); i += 2) {
            if (i + 1 >= current.size()) {
                next.push_back(current[i]);
            } else {
                team* a = current[i];
                team* b = current[i + 1];
                const bool aHigher = overallRank[a] <= overallRank[b];
                team* higher = aHigher ? a : b;
                team* lower = aHigher ? b : a;
                next.push_back(simulateSeries(higher, lower, roundIdx, isFinal, ctx, consumedPostseason));
            }
        }
        current = std::move(next);
        ++roundIdx;
    }

    team* champ = current.front();
    if (champ) champ->incrementChampionships();
    return champ;
}

} // namespace SIMULATOR
