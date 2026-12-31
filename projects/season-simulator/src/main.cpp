#include <common/cli.h>
#include <common/config.h>
#include <common/simulator.h>

#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

int main(int argc, char* argv[])
{
    const std::string programName = (argc > 0 && argv[0]) ? argv[0] : "season-simulator";

    SIMULATOR::CliOptions opts;
    try {
        opts = SIMULATOR::parseCliArgs(argc, argv);
    } catch (const std::exception& ex) {
        std::cerr << "Error: " << ex.what() << "\n"
                  << SIMULATOR::formatCliUsage(programName) << std::endl;
        return 1;
    }

    if (opts.showHelp) {
        std::cout << SIMULATOR::formatCliUsage(programName) << std::endl;
        return 0;
    }

    std::ifstream infile(opts.scheduleFile);
    if (!infile.is_open()) {
        std::cerr << "Error: failed to open schedule file: " << opts.scheduleFile << std::endl;
        return 1;
    }

    std::ofstream outFile;
    std::streambuf* oldCoutBuf = nullptr;
    if (opts.outputFile.has_value()) {
        outFile.open(*opts.outputFile);
        if (!outFile.is_open()) {
            std::cerr << "Error: failed to open output file: " << *opts.outputFile << std::endl;
            return 1;
        }
        oldCoutBuf = std::cout.rdbuf(outFile.rdbuf());
    }

    auto restoreCout = [&]() {
        if (oldCoutBuf) {
            std::cout.rdbuf(oldCoutBuf);
            oldCoutBuf = nullptr;
        }
    };

    try {
        std::time_t starttime = 0;
        std::time_t endtime = 0;
        std::time(&starttime);

        const std::string baseDir = std::filesystem::path(opts.scheduleFile).parent_path().string();
        SIMULATOR::simulator league(infile,
                                    SIMULATOR::LeagueConfig::makePreset("base"),
                                    opts.buildOverrideLines(),
                                    baseDir);
        if (opts.seed.has_value()) {
            league.seed(*opts.seed);
        }
        league.processAndRun(opts.runs);

        std::time(&endtime);
        if (league.getConfig().outputFormat == SIMULATOR::OutputFormat::Json) {
            std::cerr << "Ran in " << (endtime - starttime) << " seconds\n";
        } else {
            std::cout << "Ran in " << (endtime - starttime) << " seconds\n";
        }
    } catch (const std::exception& ex) {
        restoreCout();
        std::cerr << "Error: " << ex.what() << std::endl;
        return 1;
    }

    restoreCout();
    return 0;
}
