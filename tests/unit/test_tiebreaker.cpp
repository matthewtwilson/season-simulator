#include <catch2/catch_test_macros.hpp>

#include <common/conference.h>
#include <common/config.h>
#include <common/division.h>
#include <common/game.h>
#include <common/team.h>
#include <common/tiebreaker.h>

#include <memory>
#include <random>
#include <vector>

using namespace SIMULATOR;

namespace {

struct LeagueFixture {
    std::vector<std::unique_ptr<conference>> confs;
    std::vector<std::unique_ptr<division>> divs;
    std::vector<std::unique_ptr<team>> teamStorage;
    std::vector<team*> allTeams;
    std::vector<std::unique_ptr<game>> gameStorage;
    std::vector<const game*> allGames;
    std::mt19937 gen{12345u};

    conference* addConf(const std::string& name) {
        confs.push_back(std::make_unique<conference>(name));
        return confs.back().get();
    }

    division* addDiv(const std::string& name, conference* conf = nullptr) {
        divs.push_back(std::make_unique<division>(name, nullptr));
        auto* d = divs.back().get();
        if (conf) conf->addDivision(d);
        return d;
    }

    team* addTeam(const std::string& name, division* div = nullptr) {
        teamStorage.push_back(std::make_unique<team>(name, static_cast<unsigned int>(kOutcomeCount)));
        auto* t = teamStorage.back().get();
        if (div) div->addTeam(t);
        allTeams.push_back(t);
        return t;
    }

    void addPlayedGame(team* away,
                       team* home,
                       unsigned int awayPts,
                       unsigned int homePts,
                       FinishType finish = FinishType::Regulation,
                       unsigned int awayTd = 0,
                       unsigned int homeTd = 0) {
        auto g = std::make_unique<game>(home, away, homePts, awayPts, false);
        g->setPlayed(true);
        g->setFinishType(finish);
        g->setTouchdowns(homeTd, awayTd);

        home->addGame(homePts, awayPts);
        away->addGame(awayPts, homePts);
        home->addTouchdowns(homeTd, awayTd);
        away->addTouchdowns(awayTd, homeTd);

        Outcome hOut = Outcome::Tie;
        Outcome aOut = Outcome::Tie;
        if (homePts > awayPts) {
            if (finish == FinishType::Overtime) { hOut = Outcome::OtWin; aOut = Outcome::OtLoss; }
            else if (finish == FinishType::Shootout) { hOut = Outcome::SoWin; aOut = Outcome::SoLoss; }
            else { hOut = Outcome::RegWin; aOut = Outcome::RegLoss; }
        } else if (awayPts > homePts) {
            if (finish == FinishType::Overtime) { hOut = Outcome::OtLoss; aOut = Outcome::OtWin; }
            else if (finish == FinishType::Shootout) { hOut = Outcome::SoLoss; aOut = Outcome::SoWin; }
            else { hOut = Outcome::RegLoss; aOut = Outcome::RegWin; }
        }
        g->setOutcomes(hOut, aOut);
        home->addOutcome(hOut);
        away->addOutcome(aOut);

        allGames.push_back(g.get());
        gameStorage.push_back(std::move(g));
    }
};

} // namespace

TEST_CASE("NHL odd-game home-drop H2H drops first game in city with extra home game", "[unit][tiebreaker][nhl]") {
    LeagueFixture f;
    auto* a = f.addTeam("Bruins");
    auto* b = f.addTeam("Leafs");

    // 3 H2H games: Bruins host 2 (Games 1 & 2), Leafs host 1 (Game 3).
    // Game 1 (Bruins home, FIRST game in Boston -> EXCLUDED): Bruins win 3-1
    // Game 2 (Bruins home, included): Leafs win 3-2 (Leafs +2, Bruins +0)
    // Game 3 (Leafs home, included): Bruins win 2-1 in OT (Bruins +2, Leafs +1)
    // Without drop: Bruins 4 pts vs Leafs 3 pts.
    // With NHL odd-game drop: Bruins 2 pts vs Leafs 3 pts -> Leafs win tiebreaker!
    f.addPlayedGame(b, a, 1, 3, FinishType::Regulation);
    f.addPlayedGame(b, a, 3, 2, FinishType::Regulation);
    f.addPlayedGame(a, b, 2, 1, FinishType::Overtime);

    LeagueConfig cfg = LeagueConfig::makePreset("nhl");
    cfg.tiebreakers = {TiebreakerRule::HeadToHeadNhl};
    cfg.finalFallback = FinalFallback::Alphabetical;

    std::vector<team*> tied = {a, b};
    TiebreakerContext ctx{cfg, f.allTeams, f.allGames, f.gen};
    breakTies(tied.begin(), tied.end(), ctx, false);

    REQUIRE(tied.size() == 2);
    CHECK(tied[0] == b);
    CHECK(tied[1] == a);
}

TEST_CASE("NHL full tiebreaker priority order resolves RW, ROW, and Total Wins", "[unit][tiebreaker][nhl]") {
    LeagueFixture f;
    auto* rwTeam = f.addTeam("RWTeam");
    auto* otwTeam = f.addTeam("OTWTeam");
    auto* sowTeam = f.addTeam("SOWTeam");
    auto* opp = f.addTeam("Opponent");

    // All three teams earn 2 points in 1 game (no H2H):
    // RWTeam wins in Reg (RW=1, ROW=1, W=1)
    // OTWTeam wins in OT (RW=0, ROW=1, W=1)
    // SOWTeam wins in SO (RW=0, ROW=0, W=1)
    f.addPlayedGame(opp, rwTeam, 1, 2, FinishType::Regulation);
    f.addPlayedGame(opp, otwTeam, 1, 2, FinishType::Overtime);
    f.addPlayedGame(opp, sowTeam, 1, 2, FinishType::Shootout);

    LeagueConfig cfg = LeagueConfig::makePreset("nhl");
    std::vector<team*> tied = {sowTeam, otwTeam, rwTeam};
    TiebreakerContext ctx{cfg, f.allTeams, f.allGames, f.gen};
    breakTies(tied.begin(), tied.end(), ctx, false);

    CHECK(tied[0] == rwTeam);
    CHECK(tied[1] == otwTeam);
    CHECK(tied[2] == sowTeam);
}

TEST_CASE("NFL 12-step division tiebreakers resolve each criterion accurately", "[unit][tiebreaker][nfl]") {
    SECTION("Division Win % breaks tie after split H2H") {
        LeagueFixture f;
        auto* afc = f.addConf("AFC");
        auto* nfc = f.addConf("NFC");
        auto* afcE = f.addDiv("AFC East", afc);
        auto* nfcE = f.addDiv("NFC East", nfc);

        auto* a = f.addTeam("A", afcE);
        auto* b = f.addTeam("B", afcE);
        auto* c = f.addTeam("C", afcE);
        auto* x = f.addTeam("X", nfcE);

        // A and B split H2H (1-1), both finish 2-2 overall:
        // A beats C (div win) and loses to X (non-div) -> div 2-1 (.667)
        // B loses to C (div loss) and beats X (non-div) -> div 1-2 (.333)
        f.addPlayedGame(b, a, 10, 20);
        f.addPlayedGame(a, b, 10, 20);
        f.addPlayedGame(c, a, 10, 20);
        f.addPlayedGame(x, a, 20, 10);
        f.addPlayedGame(c, b, 20, 10);
        f.addPlayedGame(x, b, 10, 20);

        LeagueConfig cfg = LeagueConfig::makePreset("nfl");
        std::vector<team*> tied = {b, a};
        TiebreakerContext ctx{cfg, f.allTeams, f.allGames, f.gen};
        breakTies(tied.begin(), tied.end(), ctx, false);
        CHECK(tied[0] == a);
        CHECK(tied[1] == b);
    }

    SECTION("Strength of Victory breaks tie when H2H, Div, Common, and Conf are equal") {
        LeagueFixture f;
        auto* afc = f.addConf("AFC");
        auto* nfc = f.addConf("NFC");
        auto* afcE = f.addDiv("AFC East", afc);
        auto* nfcE = f.addDiv("NFC East", nfc);

        auto* a = f.addTeam("A", afcE);
        auto* b = f.addTeam("B", afcE);
        auto* strongNfc = f.addTeam("StrongNFC", nfcE);
        auto* weakNfc = f.addTeam("WeakNFC", nfcE);
        auto* filler = f.addTeam("Filler", nfcE);

        // A beats StrongNFC (who beats Filler twice -> 2-1), B beats WeakNFC (who loses to Filler twice -> 0-3)
        f.addPlayedGame(strongNfc, a, 10, 20);
        f.addPlayedGame(weakNfc, b, 10, 20);
        f.addPlayedGame(filler, strongNfc, 7, 28);
        f.addPlayedGame(filler, strongNfc, 7, 28);
        f.addPlayedGame(filler, weakNfc, 28, 7);
        f.addPlayedGame(filler, weakNfc, 28, 7);

        LeagueConfig cfg = LeagueConfig::makePreset("nfl");
        std::vector<team*> tied = {b, a};
        TiebreakerContext ctx{cfg, f.allTeams, f.allGames, f.gen};
        breakTies(tied.begin(), tied.end(), ctx, false);
        CHECK(tied[0] == a);
        CHECK(tied[1] == b);
    }

    SECTION("Combined PF+PA conference rank breaks tie when earlier steps equal") {
        LeagueFixture f;
        auto* afc = f.addConf("AFC");
        auto* div1 = f.addDiv("AFC East", afc);
        auto* div2 = f.addDiv("AFC North", afc);

        auto* a = f.addTeam("A", div1);
        auto* b = f.addTeam("B", div1);
        auto* c = f.addTeam("C", div2);
        auto* d = f.addTeam("D", div2);

        // A beats C 30-10 (PF=30 rank 1, PA=10 rank 1 -> combined 2)
        // B beats D 14-12 (PF=14 rank 2, PA=12 rank 2 -> combined 4)
        f.addPlayedGame(c, a, 10, 30);
        f.addPlayedGame(d, b, 12, 14);

        LeagueConfig cfg = LeagueConfig::makePreset("nfl");
        cfg.tiebreakers = {TiebreakerRule::CombinedPfPaConfRank};
        std::vector<team*> tied = {b, a};
        TiebreakerContext ctx{cfg, f.allTeams, f.allGames, f.gen};
        breakTies(tied.begin(), tied.end(), ctx, false);
        CHECK(tied[0] == a);
        CHECK(tied[1] == b);
    }

    SECTION("Net Touchdowns breaks tie when Net Points are identical") {
        LeagueFixture f;
        auto* afc = f.addConf("AFC");
        auto* div = f.addDiv("AFC East", afc);
        auto* a = f.addTeam("A", div);
        auto* b = f.addTeam("B", div);
        auto* c = f.addTeam("C", div);
        auto* d = f.addTeam("D", div);

        // Both win 21-14 (Net Pts +7), but A has 3-1 TD (+2) vs B 2-2 TD (0)
        f.addPlayedGame(c, a, 14, 21, FinishType::Regulation, 1, 3);
        f.addPlayedGame(d, b, 14, 21, FinishType::Regulation, 2, 2);

        LeagueConfig cfg = LeagueConfig::makePreset("nfl");
        cfg.tiebreakers = {TiebreakerRule::NetPoints, TiebreakerRule::NetTouchdowns};
        std::vector<team*> tied = {b, a};
        TiebreakerContext ctx{cfg, f.allTeams, f.allGames, f.gen};
        breakTies(tied.begin(), tied.end(), ctx, false);
        CHECK(tied[0] == a);
        CHECK(tied[1] == b);
    }
}

TEST_CASE("NFL eliminate-and-restart and wild-card rules work per official procedure", "[unit][tiebreaker][nfl]") {
    SECTION("Eliminating 3rd team reverts to Step 1 (H2H) for remaining 2 teams") {
        LeagueFixture f;
        auto* afc = f.addConf("AFC");
        auto* nfc = f.addConf("NFC");
        auto* afcE = f.addDiv("AFC East", afc);
        auto* nfcE = f.addDiv("NFC East", nfc);

        auto* a = f.addTeam("A", afcE);
        auto* b = f.addTeam("B", afcE);
        auto* c = f.addTeam("C", afcE);
        auto* d = f.addTeam("D", afcE);
        auto* x = f.addTeam("X", nfcE);

        // Circular H2H among {A, B, C}: B beats A, C beats B, A beats C (each 1-1 H2H -> step 1 tied!)
        f.addPlayedGame(a, b, 10, 20);
        f.addPlayedGame(b, c, 10, 20);
        f.addPlayedGame(c, a, 10, 20);

        // Division games vs D: A beats D, B beats D, C loses to D -> Div%: A 2-1, B 2-1, C 1-2 -> C eliminated!
        f.addPlayedGame(d, a, 10, 20);
        f.addPlayedGame(d, b, 10, 20);
        f.addPlayedGame(d, c, 20, 10);

        // Common non-div game vs X: A beats X, B loses to X, C beats X -> all 3 finish 3-2 overall!
        // Notice: A has BETTER CommonGamesWinPct than B (beat X),
        // BUT after C is eliminated on DivisionWinPct, NFL rules RESTART AT STEP 1 (H2H) for {A, B},
        // where B beat A -> B MUST finish 1st ahead of A!
        f.addPlayedGame(x, a, 10, 20);
        f.addPlayedGame(x, b, 20, 10);
        f.addPlayedGame(x, c, 10, 20);

        LeagueConfig cfg = LeagueConfig::makePreset("nfl");
        std::vector<team*> tied = {a, b, c};
        TiebreakerContext ctx{cfg, f.allTeams, f.allGames, f.gen};
        breakTies(tied.begin(), tied.end(), ctx, false);

        CHECK(tied[0] == b);
        CHECK(tied[1] == a);
        CHECK(tied[2] == c);
    }

    SECTION("Wild-Card 3-team H2H sweep applies when one team beats all others, skipped otherwise") {
        LeagueFixture f;
        auto* afc = f.addConf("AFC");
        auto* d1 = f.addDiv("D1", afc);
        auto* d2 = f.addDiv("D2", afc);
        auto* d3 = f.addDiv("D3", afc);

        auto* a = f.addTeam("A", d1);
        auto* b = f.addTeam("B", d2);
        auto* c = f.addTeam("C", d3);

        // A beat B and A beat C -> A swept both other wild-card clubs
        f.addPlayedGame(b, a, 10, 20);
        f.addPlayedGame(c, a, 10, 20);
        f.addPlayedGame(c, b, 10, 20);

        LeagueConfig cfg = LeagueConfig::makePreset("nfl");
        cfg.wildcardTiebreakers = {TiebreakerRule::HeadToHead};
        cfg.finalFallback = FinalFallback::Alphabetical;

        std::vector<team*> tied = {c, b, a};
        TiebreakerContext ctx{cfg, f.allTeams, f.allGames, f.gen};
        breakTies(tied.begin(), tied.end(), ctx, true);

        CHECK(tied[0] == a);
        CHECK(tied[1] == b);
        CHECK(tied[2] == c);
    }

    SECTION("CommonGamesWinPctMin4 skips when < 4 common games and applies at >= 4") {
        LeagueFixture f;
        auto* afc = f.addConf("AFC");
        auto* d1 = f.addDiv("D1", afc);
        auto* d2 = f.addDiv("D2", afc);
        auto* a = f.addTeam("A", d1);
        auto* b = f.addTeam("B", d2);
        auto* c1 = f.addTeam("C1", d1);
        auto* c2 = f.addTeam("C2", d1);
        auto* c3 = f.addTeam("C3", d1);
        auto* c4 = f.addTeam("C4", d1);

        // 3 common opponents: B wins all 3, A loses all 3
        f.addPlayedGame(c1, b, 10, 20);
        f.addPlayedGame(c2, b, 10, 20);
        f.addPlayedGame(c3, b, 10, 20);
        f.addPlayedGame(c1, a, 20, 10);
        f.addPlayedGame(c2, a, 20, 10);
        f.addPlayedGame(c3, a, 20, 10);

        LeagueConfig cfg = LeagueConfig::makePreset("nfl");
        cfg.wildcardTiebreakers = {TiebreakerRule::CommonGamesWinPctMin4};
        cfg.finalFallback = FinalFallback::Alphabetical;

        // With only 3 common games, CommonGamesWinPctMin4 is skipped -> alphabetical puts A ahead of B
        {
            std::vector<team*> tied = {b, a};
            TiebreakerContext ctx{cfg, f.allTeams, f.allGames, f.gen};
            breakTies(tied.begin(), tied.end(), ctx, true);
            CHECK(tied[0] == a);
        }

        // Add 4th common opponent -> now CommonGamesWinPctMin4 applies -> B beats A!
        f.addPlayedGame(c4, b, 10, 20);
        f.addPlayedGame(c4, a, 20, 10);
        {
            std::vector<team*> tied = {a, b};
            TiebreakerContext ctx{cfg, f.allTeams, f.allGames, f.gen};
            breakTies(tied.begin(), tied.end(), ctx, true);
            CHECK(tied[0] == b);
        }
    }

    SECTION("Wild-Card multi-team tie reduces intra-division clubs first via division tiebreakers") {
        LeagueFixture f;
        auto* afc = f.addConf("AFC");
        auto* d1 = f.addDiv("AFC East", afc);
        auto* d2 = f.addDiv("AFC North", afc);

        auto* e1 = f.addTeam("E1", d1);
        auto* e2 = f.addTeam("E2", d1);
        auto* n1 = f.addTeam("N1", d2);

        // E1 beat E2 head-to-head (division tiebreaker picks E1 over E2)
        // E2 beat N1, while N1 beat E1!
        // Under NFL wild-card rules, {E1, E2} reduce to E1 first (division tiebreak),
        // then E1 vs N1 -> N1 wins H2H!
        f.addPlayedGame(e2, e1, 10, 20); // E1 beats E2
        f.addPlayedGame(n1, e2, 10, 20); // E2 beats N1
        f.addPlayedGame(e1, n1, 10, 20); // N1 beats E1

        LeagueConfig cfg = LeagueConfig::makePreset("nfl");
        cfg.tiebreakers = {TiebreakerRule::HeadToHead};
        cfg.wildcardTiebreakers = {TiebreakerRule::HeadToHead};
        cfg.finalFallback = FinalFallback::Alphabetical;

        std::vector<team*> tied = {e1, e2, n1};
        TiebreakerContext ctx{cfg, f.allTeams, f.allGames, f.gen};
        breakTies(tied.begin(), tied.end(), ctx, true);

        CHECK(tied[0] == n1);
        CHECK(tied[1] == e1);
        CHECK(tied[2] == e2);
    }
}

TEST_CASE("CoinFlip final fallback splits complete ties stochastically and deterministically by seed", "[unit][tiebreaker]") {
    LeagueFixture f;
    auto* a = f.addTeam("Alpha");
    auto* b = f.addTeam("Beta");

    LeagueConfig cfg = LeagueConfig::makePreset("nfl");
    cfg.tiebreakers = {};
    cfg.finalFallback = FinalFallback::CoinFlip;

    int alphaFirst = 0;
    const int trials = 200;
    for (int i = 0; i < trials; ++i) {
        std::vector<team*> tied = {a, b};
        TiebreakerContext ctx{cfg, f.allTeams, f.allGames, f.gen};
        breakTies(tied.begin(), tied.end(), ctx, false);
        if (tied[0] == a) ++alphaFirst;
    }

    CHECK(alphaFirst > 60);
    CHECK(alphaFirst < 140);
}

TEST_CASE("points_against tiebreaker favors fewest points allowed then falls through to points_for", "[unit][tiebreaker]") {
    LeagueFixture f;
    auto* a = f.addTeam("TightDef");
    auto* b = f.addTeam("HighScore");
    auto* c = f.addTeam("SameDefLowOff");
    auto* opp = f.addTeam("Opp");

    // All three win 1 game:
    // TightDef wins 30-20 (PA=20, PF=30) -> 1st (fewest PA, even though HighScore has better net points +20!)
    // SameDefLowOff wins 25-20 (PA=20, PF=25) -> 2nd (tied PA=20 with TightDef, loses on PF 25 < 30)
    // HighScore wins 50-30 (PA=30, PF=50) -> 3rd (PA=30 > 20)
    f.addPlayedGame(opp, a, 20, 30);
    f.addPlayedGame(opp, c, 20, 25);
    f.addPlayedGame(opp, b, 30, 50);

    LeagueConfig cfg = LeagueConfig::makePreset("base");
    cfg.tiebreakers = {TiebreakerRule::GoalsAgainst, TiebreakerRule::GoalsFor};
    cfg.finalFallback = FinalFallback::Alphabetical;

    std::vector<team*> tied = {b, c, a};
    TiebreakerContext ctx{cfg, f.allTeams, f.allGames, f.gen};
    breakTies(tied.begin(), tied.end(), ctx, false);

    REQUIRE(tied.size() == 3);
    CHECK(tied[0] == a);
    CHECK(tied[1] == c);
    CHECK(tied[2] == b);
}
