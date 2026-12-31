#include "../cli.h"
#include "../config.h"

#include <sstream>
#include <stdexcept>

namespace SIMULATOR {

namespace {

unsigned long long parseUllStrict(const std::string& s, const std::string& fieldName) {
    if (s.empty() || s[0] == '-') {
        throw std::invalid_argument("Invalid " + fieldName + ": " + s);
    }
    std::size_t idx = 0;
    unsigned long long val = std::stoull(s, &idx);
    if (idx != s.size()) {
        throw std::invalid_argument("Invalid " + fieldName + ": " + s);
    }
    return val;
}

unsigned int parseUintStrict(const std::string& s, const std::string& fieldName) {
    unsigned long long val = parseUllStrict(s, fieldName);
    return static_cast<unsigned int>(val);
}

} // namespace

std::vector<std::string> CliOptions::buildOverrideLines() const {
    std::vector<std::string> lines;
    if (preset.has_value()) {
        lines.push_back("preset=" + *preset);
    }
    if (configFile.has_value()) {
        lines.push_back("config=" + *configFile);
    }
    if (format != "csv") {
        lines.push_back("output_format=" + format);
    }
    if (threads > 1) {
        lines.push_back("threads=" + std::to_string(threads));
    }
    return lines;
}

std::string formatCliUsage(const std::string& programName) {
    std::ostringstream oss;
    oss << "usage: " << programName
        << " <schedule.txt> <runs> [--preset <name>] [--config <file>] [--seed <n>]"
           " [--threads <N>] [--format csv|json] [--output <file>]";
    return oss.str();
}

CliOptions parseCliArgs(int argc, char* argv[]) {
    CliOptions opts;
    std::vector<std::string> positional;

    auto requireValue = [&](int& i, const std::string& flag) -> std::string {
        if (i + 1 >= argc) {
            throw std::invalid_argument("Missing value for " + flag);
        }
        return std::string(argv[++i]);
    };

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            opts.showHelp = true;
            return opts;
        } else if (arg == "--preset") {
            opts.preset = requireValue(i, arg);
        } else if (arg == "--config") {
            opts.configFile = requireValue(i, arg);
        } else if (arg == "--seed") {
            opts.seed = parseUintStrict(requireValue(i, arg), "seed");
        } else if (arg == "--threads") {
            opts.threads = parseUintStrict(requireValue(i, arg), "threads");
            if (opts.threads == 0) {
                throw std::invalid_argument("threads must be >= 1");
            }
        } else if (arg == "--format") {
            opts.format = toLowerString(requireValue(i, arg));
            if (opts.format != "csv" && opts.format != "json") {
                throw std::invalid_argument("Unknown format (expected csv or json): " + opts.format);
            }
        } else if (arg == "--output") {
            opts.outputFile = requireValue(i, arg);
        } else if (!arg.empty() && arg[0] == '-') {
            throw std::invalid_argument("Unknown option: " + arg);
        } else {
            positional.push_back(std::move(arg));
        }
    }

    if (positional.size() != 2) {
        throw std::invalid_argument("Expected 2 positional arguments: <schedule.txt> <runs>");
    }

    opts.scheduleFile = positional[0];
    opts.runs = parseUllStrict(positional[1], "runs");
    if (opts.runs == 0) {
        throw std::invalid_argument("runs must be >= 1");
    }

    return opts;
}

} // namespace SIMULATOR
