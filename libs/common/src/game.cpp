#include "../game.h"
#include "../team.h"

namespace SIMULATOR {

game::game()
    : home(nullptr)
    , away(nullptr)
    , sea(undefined)
    , home_points(0)
    , away_points(0)
    , home_touchdowns(0)
    , away_touchdowns(0)
    , finish_type(FinishType::Regulation)
    , home_outcome(Outcome::Tie)
    , away_outcome(Outcome::Tie)
    , sim_home_points(0)
    , sim_away_points(0)
    , sim_home_touchdowns(0)
    , sim_away_touchdowns(0)
    , sim_finish_type(FinishType::Regulation)
    , sim_home_outcome(Outcome::Tie)
    , sim_away_outcome(Outcome::Tie)
    , played(false)
    , neutral_site(false)
    , preseason(false)
{
}

game::game(team* inhome, team* inaway, unsigned int inhome_points, unsigned int inaway_points, bool inpreseason)
    : home(inhome)
    , away(inaway)
    , sea(inpreseason ? pre : regular)
    , home_points(inhome_points)
    , away_points(inaway_points)
    , home_touchdowns(0)
    , away_touchdowns(0)
    , finish_type(FinishType::Regulation)
    , home_outcome(Outcome::Tie)
    , away_outcome(Outcome::Tie)
    , sim_home_points(0)
    , sim_away_points(0)
    , sim_home_touchdowns(0)
    , sim_away_touchdowns(0)
    , sim_finish_type(FinishType::Regulation)
    , sim_home_outcome(Outcome::Tie)
    , sim_away_outcome(Outcome::Tie)
    , played(false)
    , neutral_site(false)
    , preseason(inpreseason)
{
    game::result end;
    if (inhome_points > inaway_points) {
        end = {1.0, 0.0, 0.0};
        home_outcome = Outcome::RegWin;
        away_outcome = Outcome::RegLoss;
    } else if (inaway_points > inhome_points) {
        end = {0.0, 1.0, 0.0};
        home_outcome = Outcome::RegLoss;
        away_outcome = Outcome::RegWin;
    } else {
        end = {0.0, 0.0, 1.0};
        home_outcome = Outcome::Tie;
        away_outcome = Outcome::Tie;
    }
    setResult(end);
}

game::~game() = default;

void game::setResult(const result& r) { res = r; }
const game::result& game::getResult() const { return res; }
void game::setProbability(const result& r) { probability = r; }
const game::result& game::getProbability() const { return probability; }
team* game::getHome() const { return home; }
team* game::getAway() const { return away; }
unsigned int game::getHomePoints() const { return home_points; }
unsigned int game::getAwayPoints() const { return away_points; }

void game::setTouchdowns(unsigned int homeTd, unsigned int awayTd) {
    home_touchdowns = homeTd;
    away_touchdowns = awayTd;
}

unsigned int game::getHomeTouchdowns() const { return home_touchdowns; }
unsigned int game::getAwayTouchdowns() const { return away_touchdowns; }

void game::setFinishType(FinishType finish) { finish_type = finish; }
FinishType game::getFinishType() const { return finish_type; }

void game::setOutcomes(Outcome homeOut, Outcome awayOut) {
    home_outcome = homeOut;
    away_outcome = awayOut;
    if (homeOut == Outcome::RegWin || homeOut == Outcome::OtWin || homeOut == Outcome::SoWin) {
        res = {1.0, 0.0, 0.0};
    } else if (awayOut == Outcome::RegWin || awayOut == Outcome::OtWin || awayOut == Outcome::SoWin) {
        res = {0.0, 1.0, 0.0};
    } else {
        res = {0.0, 0.0, 1.0};
    }
}

Outcome game::getHomeOutcome() const { return home_outcome; }
Outcome game::getAwayOutcome() const { return away_outcome; }

void game::setSimulatedOutcome(unsigned int hp, unsigned int ap, FinishType finish, Outcome homeOut, Outcome awayOut) {
    sim_home_points = hp;
    sim_away_points = ap;
    sim_home_touchdowns = 0;
    sim_away_touchdowns = 0;
    sim_finish_type = finish;
    sim_home_outcome = homeOut;
    sim_away_outcome = awayOut;
    if (homeOut == Outcome::RegWin || homeOut == Outcome::OtWin || homeOut == Outcome::SoWin) {
        res = {1.0, 0.0, 0.0};
    } else if (awayOut == Outcome::RegWin || awayOut == Outcome::OtWin || awayOut == Outcome::SoWin) {
        res = {0.0, 1.0, 0.0};
    } else {
        res = {0.0, 0.0, 1.0};
    }
}

void game::setSimulatedTouchdowns(unsigned int homeTd, unsigned int awayTd) {
    sim_home_touchdowns = homeTd;
    sim_away_touchdowns = awayTd;
}

unsigned int game::getEffectiveHomePoints() const { return played ? home_points : sim_home_points; }
unsigned int game::getEffectiveAwayPoints() const { return played ? away_points : sim_away_points; }
unsigned int game::getEffectiveHomeTouchdowns() const { return played ? home_touchdowns : sim_home_touchdowns; }
unsigned int game::getEffectiveAwayTouchdowns() const { return played ? away_touchdowns : sim_away_touchdowns; }
Outcome game::getEffectiveHomeOutcome() const { return played ? home_outcome : sim_home_outcome; }
Outcome game::getEffectiveAwayOutcome() const { return played ? away_outcome : sim_away_outcome; }
FinishType game::getEffectiveFinishType() const { return played ? finish_type : sim_finish_type; }
bool game::isPlayed() const { return played; }
void game::setPlayed(bool p) { played = p; }
void game::setNeutralSite(bool neutral) { neutral_site = neutral; }
bool game::isNeutralSite() const { return neutral_site; }
void game::setSeasonType(season s) { sea = s; }
game::season game::getSeasonType() const { return sea; }

} // namespace SIMULATOR
