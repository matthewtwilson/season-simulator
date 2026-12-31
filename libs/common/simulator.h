#pragma once

#include "config.h"
#include "playoffs.h"
#include <istream>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace SIMULATOR {

class team;
class division;
class conference;
class game;

class simulator
{
public:
    explicit simulator(std::istream& infile);
    simulator(std::istream& infile,
              LeagueConfig initialConfig,
              std::vector<std::string> cliOverrideLines = {},
              std::string scheduleBaseDir = "");
    ~simulator();

    void processAndRun(unsigned long long runs);
    void seed(unsigned int s);
    void setThreads(unsigned int numThreads);
    unsigned int getThreads() const;
    const LeagueConfig& getConfig() const;

    double computeTeamStrength(const team* t) const;
    static double computeLog5WinProb(double pHome, double pAway, double oddsBias = 1.0);

protected:
    team* createTeam(const std::string& inName);
    division* createDivision(const std::string& inName);
    conference* createConference(const std::string& inName);

    void initializeRecordLabels(unsigned int seasonLength);
    unsigned int calculateRecordBucketFromResults(const std::vector<unsigned int>& real,
                                                  const std::vector<unsigned int>& proj) const;
    double calculatePrimarySortKey(const team* t) const;

    void processRegularSeasonGame(const std::string& line);
    void precalculateProbability(game* g);
    void simulateOneFutureGame(game* g);
    void resolveTiedGame(game* g,
                         unsigned int homeGoals,
                         unsigned int awayGoals,
                         bool trackGoals,
                         bool trackTouchdowns = false);
    team* simulatePlayoffGame(team* home, team* away, bool neutral);
    void sortGroup(std::vector<team*>& group, bool isWildcard);
    void sortTeams();
    void breakTie(std::vector<team*>::iterator first,
                  std::vector<team*>::iterator last,
                  bool isWildcard = false);
    void simulateFutureGames(unsigned long long runs);
    void runSimulationLoop(unsigned long long runs, bool reportProgress);
    void output();
    void outputCsv();
    void outputJson();

    team* getTeam(const std::string& name) const;
    division* getDivision(const std::string& name) const;
    conference* getConference(const std::string& name) const;

    std::vector<std::unique_ptr<team>> teamStorage;
    std::vector<team*> teams;
    std::vector<std::unique_ptr<conference>> conferences;
    std::vector<std::unique_ptr<division>> divisions;
    std::vector<std::unique_ptr<game>> playedGames;
    std::vector<std::unique_ptr<game>> futureGames;
    std::vector<const game*> allRegularGames;
    std::vector<std::unique_ptr<game>> playedPostseasonGames;
    std::vector<const game*> playedPostseasonGamePtrs;

    std::vector<std::pair<bool, std::string>> recordLabels;
    unsigned int points;
    unsigned int preseasonPoints;
    unsigned int preseasonGamesCount;
    unsigned long long totalRuns;
    PlayoffStructure playoffStructure;
    std::mt19937 gen;
    LeagueConfig config;

private:
    void processFile();
    void runSimulation(unsigned long long runs);
    void applyCliOverridesOnce();
    void processSetting(const std::string& line);
    void processConference(const std::string& line);
    void processDivision(const std::string& line);
    void processTeam(const std::string& line);
    void processPreseasonGame(const std::string& line);
    void processPostseasonGame(const std::string& line);

    void effectiveTeamStats(const team* t, double& effPf, double& effPa, double& effGp) const;
    double effectiveLeaguePpg() const;
    std::vector<double> computeMatchupParams(const team* home, const team* away, bool neutral) const;
    std::unique_ptr<simulator> cloneForWorker(std::istream& dummyStream, unsigned int workerSeed) const;

    unsigned int getTeamTotalPoints(const team* t) const;
    double getTeamPointsPct(const team* t) const;

    std::istream& file;
    std::vector<std::string> cliOverrideLines;
    std::string scheduleBaseDir;
    bool cliOverridesApplied;
    unsigned int seasonLengthCached;
};

} // namespace SIMULATOR
