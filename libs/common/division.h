#pragma once

#include <string>
#include <vector>

namespace SIMULATOR {

class simulator;
class team;
class conference;

class division
{
public:
    division(const std::string& inName, SIMULATOR::simulator* inSimulator);
    ~division();

    const std::string& getName() const;
    void addTeam(team* tm);
    team* getTeam(unsigned int index);
    std::vector<team*> getDivisionTeams() const;

    void setConference(conference* conf);
    conference* getConference() const;

protected:
    std::vector<team*> teams;
    simulator* sim;

private:
    std::string name;
    conference* parent_conference;
};

} // namespace SIMULATOR
