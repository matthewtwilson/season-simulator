#pragma once

#include <string>
#include <vector>

namespace SIMULATOR {

class team;
class division;

class conference
{
public:
    explicit conference(const std::string& inName);
    ~conference();

    const std::string& getName() const;
    void addDivision(SIMULATOR::division* div);
    division* getDivision(const std::string& divName) const;
    const std::vector<division*>& getDivisions() const;
    std::vector<team*> getConferenceTeams() const;

private:
    std::string name;
    std::vector<division*> divisions;
};

} // namespace SIMULATOR
