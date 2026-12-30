#include "../division.h"
#include "../conference.h"
#include "../simulator.h"
#include "../team.h"

namespace SIMULATOR {

division::division(const std::string& inName, SIMULATOR::simulator* inSimulator)
    : sim(inSimulator)
    , name(inName)
    , parent_conference(nullptr)
{
}

division::~division() = default;

const std::string& division::getName() const {
    return name;
}

void division::addTeam(team* tm) {
    teams.push_back(tm);
    if (tm) {
        tm->setDivision(this);
        if (parent_conference) {
            tm->setConference(parent_conference);
        }
    }
}

team* division::getTeam(unsigned int index) {
    if (index < teams.size()) {
        return teams[index];
    }
    return nullptr;
}

std::vector<team*> division::getDivisionTeams() const {
    return teams;
}

void division::setConference(conference* conf) {
    parent_conference = conf;
    for (auto* t : teams) {
        if (t) t->setConference(conf);
    }
}

conference* division::getConference() const {
    return parent_conference;
}

} // namespace SIMULATOR
