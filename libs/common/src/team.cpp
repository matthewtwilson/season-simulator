#include "../team.h"
#include <algorithm>
#include <cassert>
#include <stdexcept>

namespace SIMULATOR {

team::team(const std::string& inName, unsigned int numResults)
    : playoff_berths(0)
    , championships(0)
    , preseason_points_for(0)
    , preseason_points_against(0)
    , preseason_games_played(0)
    , points_for(0)
    , points_against(0)
    , projected_points_for(0)
    , projected_points_against(0)
    , real_shutouts(0)
    , projected_shutouts(0)
    , touchdowns_for(0)
    , touchdowns_against(0)
    , projected_touchdowns_for(0)
    , projected_touchdowns_against(0)
    , name(inName)
    , num_results(numResults)
    , games_played(0)
    , projected_games_played(0)
    , manual_rating(std::nullopt)
    , team_division(nullptr)
    , team_conference(nullptr)
{
    results.resize(num_results, 0);
    projected_results.resize(num_results, 0);
}

team::~team() = default;

const std::string& team::getName() const {
    return name;
}

void team::addGame(unsigned int pf, unsigned int pa) {
    points_for += pf;
    points_against += pa;
    if (pa == 0) ++real_shutouts;
}

void team::addPreseasonGame(unsigned int pf, unsigned int pa) {
    preseason_points_for += pf;
    preseason_points_against += pa;
    ++preseason_games_played;
}

void team::addResult(const std::vector<unsigned int>& result) {
    if (result.size() != results.size()) {
        throw std::runtime_error("team::addResult vectors not same size");
    }

    for (std::size_t i = 0; i < result.size(); ++i) {
        results[i] += result[i];
    }

    ++games_played;
}

void team::addProjectedResult(const std::vector<unsigned int>& result) {
    if (result.size() != projected_results.size()) {
        throw std::runtime_error("team::addProjectedResult vectors not same size");
    }

    for (std::size_t i = 0; i < result.size(); ++i) {
        projected_results[i] += result[i];
    }

    ++projected_games_played;
}

void team::addOutcome(Outcome outcome) {
    const auto idx = static_cast<std::size_t>(outcome);
    if (idx >= results.size()) {
        throw std::runtime_error("team::addOutcome outcome index out of range");
    }
    ++results[idx];
    ++games_played;
}

void team::addProjectedOutcome(Outcome outcome) {
    const auto idx = static_cast<std::size_t>(outcome);
    if (idx >= projected_results.size()) {
        throw std::runtime_error("team::addProjectedOutcome outcome index out of range");
    }
    ++projected_results[idx];
    ++projected_games_played;
}

unsigned int team::getOutcomeCount(Outcome outcome) const {
    const auto idx = static_cast<std::size_t>(outcome);
    return (idx < results.size()) ? results[idx] : 0u;
}

unsigned int team::getProjectedOutcomeCount(Outcome outcome) const {
    const auto idx = static_cast<std::size_t>(outcome);
    return (idx < projected_results.size()) ? projected_results[idx] : 0u;
}

unsigned int team::getTotalOutcomeCount(Outcome outcome) const {
    return getOutcomeCount(outcome) + getProjectedOutcomeCount(outcome);
}

void team::addProjectedGoals(unsigned int pf, unsigned int pa) {
    projected_points_for += pf;
    projected_points_against += pa;
    if (pa == 0) ++projected_shutouts;
}

void team::addTouchdowns(unsigned int tdFor, unsigned int tdAgainst) {
    touchdowns_for += tdFor;
    touchdowns_against += tdAgainst;
}

void team::addProjectedTouchdowns(unsigned int tdFor, unsigned int tdAgainst) {
    projected_touchdowns_for += tdFor;
    projected_touchdowns_against += tdAgainst;
}

void team::initializeRecordBuckets(unsigned int sz) {
    recordBuckets.assign(sz, 0);
}

void team::initializePositionBuckets(unsigned int sz) {
    positionBuckets.assign(sz, 0);
}

void team::initializePlayoffBuckets(unsigned int maxSeeds, unsigned int maxRounds) {
    playoff_berths = 0;
    championships = 0;
    seedBuckets.assign(maxSeeds, 0);
    roundBuckets.assign(maxRounds, 0);
}

void team::incrementPlayoffBerth() {
    ++playoff_berths;
}

void team::incrementSeedBucket(unsigned int seedIndex) {
    if (seedIndex < seedBuckets.size()) {
        ++seedBuckets[seedIndex];
    }
}

void team::incrementRoundReached(unsigned int roundIndex) {
    if (roundIndex < roundBuckets.size()) {
        ++roundBuckets[roundIndex];
    }
}

void team::incrementChampionships() {
    ++championships;
}

unsigned int team::getPlayoffBerths() const { return playoff_berths; }
unsigned int team::getChampionships() const { return championships; }
const std::vector<unsigned int>& team::getSeedBuckets() const { return seedBuckets; }
const std::vector<unsigned int>& team::getRoundBuckets() const { return roundBuckets; }

const std::vector<unsigned int>& team::getResults() const {
    return results;
}

const std::vector<unsigned int>& team::getProjectedResults() const {
    return projected_results;
}

void team::cleanupProjections() {
    std::fill(projected_results.begin(), projected_results.end(), 0);
    projected_games_played = 0;
    projected_points_for = 0;
    projected_points_against = 0;
    projected_shutouts = 0;
    projected_touchdowns_for = 0;
    projected_touchdowns_against = 0;
}

void team::incrementRecordBucket(unsigned int x) {
    assert(x < recordBuckets.size());
    ++recordBuckets[x];
}

void team::incrementPositionBucket(unsigned int pos) {
    assert(pos < positionBuckets.size());
    ++positionBuckets[pos];
}

const std::vector<unsigned int>& team::getRecordBuckets() const {
    return recordBuckets;
}

const std::vector<unsigned int>& team::getPositionBuckets() const {
    return positionBuckets;
}

unsigned int team::getPointsFor() const { return points_for; }
unsigned int team::getPointsAgainst() const { return points_against; }
unsigned int team::getPreseasonPointsFor() const { return preseason_points_for; }
unsigned int team::getPreseasonPointsAgainst() const { return preseason_points_against; }
unsigned int team::getPreseasonGamesPlayed() const { return preseason_games_played; }
unsigned int team::getGamesPlayed() const { return games_played; }
unsigned int team::getProjectedGamesPlayed() const { return projected_games_played; }
unsigned int team::getProjectedPointsFor() const { return projected_points_for; }
unsigned int team::getProjectedPointsAgainst() const { return projected_points_against; }
unsigned int team::getRealShutouts() const { return real_shutouts; }
unsigned int team::getProjectedShutouts() const { return projected_shutouts; }
unsigned int team::getTouchdownsFor() const { return touchdowns_for; }
unsigned int team::getTouchdownsAgainst() const { return touchdowns_against; }
unsigned int team::getProjectedTouchdownsFor() const { return projected_touchdowns_for; }
unsigned int team::getProjectedTouchdownsAgainst() const { return projected_touchdowns_against; }

void team::setManualRating(double rating) { manual_rating = rating; }
std::optional<double> team::getManualRating() const { return manual_rating; }
void team::setDivision(division* div) { team_division = div; }
division* team::getDivision() const { return team_division; }
void team::setConference(conference* conf) { team_conference = conf; }
conference* team::getConference() const { return team_conference; }

void team::copyRealStateFrom(const team& other) {
    results = other.results;
    projected_results.assign(other.projected_results.size(), 0);
    num_results = other.num_results;
    preseason_points_for = other.preseason_points_for;
    preseason_points_against = other.preseason_points_against;
    preseason_games_played = other.preseason_games_played;
    points_for = other.points_for;
    points_against = other.points_against;
    real_shutouts = other.real_shutouts;
    touchdowns_for = other.touchdowns_for;
    touchdowns_against = other.touchdowns_against;
    games_played = other.games_played;
    manual_rating = other.manual_rating;
    recordBuckets.assign(other.recordBuckets.size(), 0);
    positionBuckets.assign(other.positionBuckets.size(), 0);
    seedBuckets.assign(other.seedBuckets.size(), 0);
    roundBuckets.assign(other.roundBuckets.size(), 0);
    playoff_berths = 0;
    championships = 0;
}

void team::mergeAccumulatedBucketsFrom(const team& other) {
    const std::size_t rbSz = std::min(recordBuckets.size(), other.recordBuckets.size());
    for (std::size_t i = 0; i < rbSz; ++i) {
        recordBuckets[i] += other.recordBuckets[i];
    }
    const std::size_t pbSz = std::min(positionBuckets.size(), other.positionBuckets.size());
    for (std::size_t i = 0; i < pbSz; ++i) {
        positionBuckets[i] += other.positionBuckets[i];
    }
    const std::size_t sbSz = std::min(seedBuckets.size(), other.seedBuckets.size());
    for (std::size_t i = 0; i < sbSz; ++i) {
        seedBuckets[i] += other.seedBuckets[i];
    }
    const std::size_t rndSz = std::min(roundBuckets.size(), other.roundBuckets.size());
    for (std::size_t i = 0; i < rndSz; ++i) {
        roundBuckets[i] += other.roundBuckets[i];
    }
    playoff_berths += other.playoff_berths;
    championships += other.championships;
}

} // namespace SIMULATOR
