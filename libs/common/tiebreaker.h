#pragma once

#include "config.h"
#include <random>
#include <vector>

namespace SIMULATOR {

class team;
class game;

struct TiebreakerContext {
    const LeagueConfig& config;
    const std::vector<team*>& allTeams;
    const std::vector<const game*>& allGames; // in schedule order
    std::mt19937& gen;
};

void breakTies(std::vector<team*>::iterator first,
               std::vector<team*>::iterator last,
               const TiebreakerContext& ctx,
               bool isWildcard = false);

} // namespace SIMULATOR
