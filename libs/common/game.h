#pragma once

#include "config.h"
#include <vector>

namespace SIMULATOR {

class team;

class game
{
public:
    using result = std::vector<double>;
    enum season { undefined, pre, regular, post };

    game();
    game(team* inhome, team* inaway, unsigned int inhome_points, unsigned int inaway_points, bool inpreseason);
    ~game();

    void setResult(const result& r);
    const result& getResult() const;
    void setProbability(const result& r);
    const result& getProbability() const;

    team* getHome() const;
    team* getAway() const;

    unsigned int getHomePoints() const;
    unsigned int getAwayPoints() const;

    void setTouchdowns(unsigned int homeTd, unsigned int awayTd);
    unsigned int getHomeTouchdowns() const;
    unsigned int getAwayTouchdowns() const;

    void setFinishType(FinishType finish);
    FinishType getFinishType() const;

    void setOutcomes(Outcome homeOut, Outcome awayOut);
    Outcome getHomeOutcome() const;
    Outcome getAwayOutcome() const;

    void setSimulatedOutcome(unsigned int hp, unsigned int ap, FinishType finish, Outcome homeOut, Outcome awayOut);
    void setSimulatedTouchdowns(unsigned int homeTd, unsigned int awayTd);
    unsigned int getEffectiveHomePoints() const;
    unsigned int getEffectiveAwayPoints() const;
    unsigned int getEffectiveHomeTouchdowns() const;
    unsigned int getEffectiveAwayTouchdowns() const;
    Outcome getEffectiveHomeOutcome() const;
    Outcome getEffectiveAwayOutcome() const;
    FinishType getEffectiveFinishType() const;
    bool isPlayed() const;
    void setPlayed(bool p);

    void setNeutralSite(bool neutral);
    bool isNeutralSite() const;

    void setSeasonType(season s);
    season getSeasonType() const;

private:
    team* home;
    team* away;
    result res;
    result probability;
    season sea;
    unsigned int home_points;
    unsigned int away_points;
    unsigned int home_touchdowns;
    unsigned int away_touchdowns;
    FinishType finish_type;
    Outcome home_outcome;
    Outcome away_outcome;

    unsigned int sim_home_points;
    unsigned int sim_away_points;
    unsigned int sim_home_touchdowns;
    unsigned int sim_away_touchdowns;
    FinishType sim_finish_type;
    Outcome sim_home_outcome;
    Outcome sim_away_outcome;

    bool played;
    bool neutral_site;
    bool preseason;
};

} // namespace SIMULATOR
