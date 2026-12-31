#pragma once

#include "config.h"
#include <optional>
#include <string>
#include <vector>

namespace SIMULATOR {

class division;
class conference;

class team
{
public:
    explicit team(const std::string& inName, unsigned int numResults = static_cast<unsigned int>(kOutcomeCount));
    virtual ~team();

    const std::string& getName() const;

    void addGame(unsigned int pf, unsigned int pa);
    void addPreseasonGame(unsigned int pf, unsigned int pa);
    void addResult(const std::vector<unsigned int>& result);
    void addProjectedResult(const std::vector<unsigned int>& result);
    void addOutcome(Outcome outcome);
    void addProjectedOutcome(Outcome outcome);

    unsigned int getOutcomeCount(Outcome outcome) const;
    unsigned int getProjectedOutcomeCount(Outcome outcome) const;
    unsigned int getTotalOutcomeCount(Outcome outcome) const;

    void initializeRecordBuckets(unsigned int sz);
    void initializePositionBuckets(unsigned int sz);
    void incrementPositionBucket(unsigned int pos);
    const std::vector<unsigned int>& getPositionBuckets() const;

    void initializePlayoffBuckets(unsigned int maxSeeds, unsigned int maxRounds);
    void incrementPlayoffBerth();
    void incrementSeedBucket(unsigned int seedIndex);
    void incrementRoundReached(unsigned int roundIndex);
    void incrementChampionships();
    unsigned int getPlayoffBerths() const;
    unsigned int getChampionships() const;
    const std::vector<unsigned int>& getSeedBuckets() const;
    const std::vector<unsigned int>& getRoundBuckets() const;
    const std::vector<unsigned int>& getResults() const;
    const std::vector<unsigned int>& getProjectedResults() const;
    virtual void cleanupProjections();
    void incrementRecordBucket(unsigned int x);
    const std::vector<unsigned int>& getRecordBuckets() const;

    unsigned int getPointsFor() const;
    unsigned int getPointsAgainst() const;
    unsigned int getPreseasonPointsFor() const;
    unsigned int getPreseasonPointsAgainst() const;
    unsigned int getPreseasonGamesPlayed() const;
    unsigned int getGamesPlayed() const;
    unsigned int getProjectedGamesPlayed() const;

    void addProjectedGoals(unsigned int pf, unsigned int pa);
    unsigned int getProjectedPointsFor() const;
    unsigned int getProjectedPointsAgainst() const;
    unsigned int getRealShutouts() const;
    unsigned int getProjectedShutouts() const;

    void addTouchdowns(unsigned int tdFor, unsigned int tdAgainst);
    void addProjectedTouchdowns(unsigned int tdFor, unsigned int tdAgainst);
    unsigned int getTouchdownsFor() const;
    unsigned int getTouchdownsAgainst() const;
    unsigned int getProjectedTouchdownsFor() const;
    unsigned int getProjectedTouchdownsAgainst() const;

    void setManualRating(double rating);
    std::optional<double> getManualRating() const;

    void setDivision(division* div);
    division* getDivision() const;
    void setConference(conference* conf);
    conference* getConference() const;

    void copyRealStateFrom(const team& other);
    void mergeAccumulatedBucketsFrom(const team& other);

protected:
    std::vector<unsigned int> recordBuckets;
    std::vector<unsigned int> positionBuckets;
    std::vector<unsigned int> seedBuckets;
    std::vector<unsigned int> roundBuckets;
    unsigned int playoff_berths;
    unsigned int championships;
    std::vector<unsigned int> results;
    std::vector<unsigned int> projected_results;

    unsigned int preseason_points_for;
    unsigned int preseason_points_against;
    unsigned int preseason_games_played;
    unsigned int points_for;
    unsigned int points_against;

    unsigned int projected_points_for;
    unsigned int projected_points_against;
    unsigned int real_shutouts;
    unsigned int projected_shutouts;

    unsigned int touchdowns_for;
    unsigned int touchdowns_against;
    unsigned int projected_touchdowns_for;
    unsigned int projected_touchdowns_against;

private:
    std::string name;
    unsigned int num_results;
    unsigned int games_played;
    unsigned int projected_games_played;
    std::optional<double> manual_rating;
    division* team_division;
    conference* team_conference;
};

} // namespace SIMULATOR
