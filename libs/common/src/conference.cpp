#include "../conference.h"
#include "../division.h"
#include "../team.h"
#include <algorithm>

namespace SIMULATOR {

conference::conference(const std::string& inName)
    : name(inName)
{
}

conference::~conference() = default;

const std::string& conference::getName() const {
    return name;
}

void conference::addDivision(division* div) {
    divisions.push_back(div);
    if (div) {
        div->setConference(this);
    }
}

division* conference::getDivision(const std::string& divName) const {
    auto it = std::find_if(divisions.begin(), divisions.end(),
                           [&divName](division* d) { return d && d->getName() == divName; });
    return (it == divisions.end()) ? nullptr : *it;
}

const std::vector<division*>& conference::getDivisions() const {
    return divisions;
}

std::vector<team*> conference::getConferenceTeams() const {
    std::vector<team*> retval;
    for (auto* divIt : divisions) {
        if (!divIt) continue;
        for (auto* teamIt : divIt->getDivisionTeams()) {
            retval.push_back(teamIt);
        }
    }
    return retval;
}

} // namespace SIMULATOR
