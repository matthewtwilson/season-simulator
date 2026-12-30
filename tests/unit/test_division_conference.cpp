#include <catch2/catch_test_macros.hpp>

#include <common/conference.h>
#include <common/division.h>
#include <common/team.h>
#include <vector>

using SIMULATOR::conference;
using SIMULATOR::division;
using SIMULATOR::team;

TEST_CASE("division manages teams and guards index bounds", "[unit][division]") {
    division div("AFC East", nullptr);
    CHECK(div.getName() == "AFC East");
    CHECK(div.getDivisionTeams().empty());
    CHECK(div.getTeam(0) == nullptr);

    team bills("Buffalo Bills", 3);
    team dolphins("Miami Dolphins", 3);
    div.addTeam(&bills);
    div.addTeam(&dolphins);

    REQUIRE(div.getDivisionTeams().size() == 2);
    CHECK(div.getTeam(0) == &bills);
    CHECK(div.getTeam(1) == &dolphins);
    CHECK(div.getTeam(2) == nullptr);
    CHECK(div.getTeam(100) == nullptr);
}

TEST_CASE("conference manages divisions and aggregates conference teams", "[unit][conference]") {
    conference conf("AFC");
    CHECK(conf.getName() == "AFC");
    CHECK(conf.getDivision("AFC East") == nullptr);
    CHECK(conf.getDivision("") == nullptr);
    CHECK(conf.getConferenceTeams().empty());

    division east("AFC East", nullptr);
    division north("AFC North", nullptr);
    division emptyDiv("AFC Empty", nullptr);

    team bills("Buffalo Bills", 3);
    team dolphins("Miami Dolphins", 3);
    team ravens("Baltimore Ravens", 3);
    east.addTeam(&bills);
    east.addTeam(&dolphins);
    north.addTeam(&ravens);

    conf.addDivision(&east);
    conf.addDivision(&emptyDiv);
    conf.addDivision(&north);

    CHECK(conf.getDivision("AFC East") == &east);
    CHECK(conf.getDivision("AFC North") == &north);
    CHECK(conf.getDivision("AFC Empty") == &emptyDiv);
    CHECK(conf.getDivision("NFC East") == nullptr);

    auto allTeams = conf.getConferenceTeams();
    REQUIRE(allTeams.size() == 3);
    CHECK(allTeams[0] == &bills);
    CHECK(allTeams[1] == &dolphins);
    CHECK(allTeams[2] == &ravens);
}
