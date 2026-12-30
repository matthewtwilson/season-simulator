#pragma once

#include <optional>
#include <string>
#include <vector>

namespace SIMULATOR {

struct CliOptions {
    std::string scheduleFile;
    unsigned long long runs = 0;
    std::optional<std::string> preset;
    std::optional<std::string> configFile;
    std::optional<unsigned int> seed;
    unsigned int threads = 1;
    std::string format = "csv";
    std::optional<std::string> outputFile;
    bool showHelp = false;

    std::vector<std::string> buildOverrideLines() const;
};

CliOptions parseCliArgs(int argc, char* argv[]);
std::string formatCliUsage(const std::string& programName);

} // namespace SIMULATOR
