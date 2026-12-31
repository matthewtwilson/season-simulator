#pragma once

#include "config.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace SIMULATOR {

class team;
class division;
class conference;
class game;

struct PlayoffStructure {
    unsigned int maxSeedsPerBracket = 0;
    unsigned int conferenceRounds = 0;
    unsigned int totalRounds = 0;
    bool multiConference = false;
    std::vector<std::string> roundLabels;
};

struct PlayoffContext {
    const LeagueConfig& config;
    const std::vector<team*>& sortedTeams;
    const std::vector<std::unique_ptr<conference>>& conferences;
    const std::vector<std::unique_ptr<division>>& divisions;
    const std::vector<const game*>& playedPostseasonGames;
    std::function<void(std::vector<team*>&, bool)> sortGroup;
    std::function<team*(team*, team*, bool)> simulatePlayoffGame;
};

std::vector<std::size_t> buildStandardBracketOrder(std::size_t pow2Size);

PlayoffStructure computePlayoffStructure(const LeagueConfig& config,
                                         const std::vector<team*>& allTeams,
                                         const std::vector<std::unique_ptr<conference>>& conferences,
                                         const std::vector<std::unique_ptr<division>>& divisions);

// Runs one postseason simulation given current regular-season standings and records
// per-team berth, seed, round-advancement, and championship counts.
team* simulatePostseason(const PlayoffContext& ctx, const PlayoffStructure& structure);

} // namespace SIMULATOR
