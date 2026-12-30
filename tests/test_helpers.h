#pragma once

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace test_support {

class TempFile {
public:
    explicit TempFile(const std::string& content, const std::string& prefix = "sim_test_") {
        static std::atomic<unsigned long long> counter{0};
        auto id = counter.fetch_add(1);
        path_ = std::filesystem::temp_directory_path() /
                (prefix + std::to_string(id) + ".txt");
        std::ofstream out(path_, std::ios::binary);
        if (!out) {
            throw std::runtime_error("Failed to create temp file: " + path_.string());
        }
        out << content;
    }

    ~TempFile() {
        std::error_code ec;
        std::filesystem::remove(path_, ec);
    }

    TempFile(const TempFile&) = delete;
    TempFile& operator=(const TempFile&) = delete;

    const std::filesystem::path& path() const { return path_; }
    std::string string() const { return path_.string(); }

private:
    std::filesystem::path path_;
};

struct CapturedStreams {
    std::string out;
    std::string err;
};

template <typename Fn>
CapturedStreams captureStreams(Fn&& fn) {
    std::ostringstream outBuf;
    std::ostringstream errBuf;

    auto* oldOut = std::cout.rdbuf(outBuf.rdbuf());
    auto* oldErr = std::cerr.rdbuf(errBuf.rdbuf());
    const auto oldOutFlags = std::cout.flags();
    const auto oldOutPrec = std::cout.precision();
    const auto oldErrFlags = std::cerr.flags();
    const auto oldErrPrec = std::cerr.precision();

    try {
        fn();
    } catch (...) {
        std::cout.rdbuf(oldOut);
        std::cerr.rdbuf(oldErr);
        std::cout.flags(oldOutFlags);
        std::cout.precision(oldOutPrec);
        std::cerr.flags(oldErrFlags);
        std::cerr.precision(oldErrPrec);
        throw;
    }

    std::cout.rdbuf(oldOut);
    std::cerr.rdbuf(oldErr);
    std::cout.flags(oldOutFlags);
    std::cout.precision(oldOutPrec);
    std::cerr.flags(oldErrFlags);
    std::cerr.precision(oldErrPrec);

    return {outBuf.str(), errBuf.str()};
}

inline std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream is(text);
    std::string line;
    while (std::getline(is, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(line);
    }
    return lines;
}

struct ProcessResult {
    int exitCode = -1;
    std::string out;
    std::string err;
};

inline ProcessResult runProcess(const std::string& exePath, const std::vector<std::string>& args) {
    TempFile outFile("", "sim_stdout_");
    TempFile errFile("", "sim_stderr_");

    std::ostringstream cmd;
#ifdef _WIN32
    // Windows cmd.exe requires outer quotes when the executable path is quoted.
    cmd << "\"\"" << exePath << "\"";
    for (const auto& arg : args) {
        cmd << " \"" << arg << "\"";
    }
    cmd << " > \"" << outFile.string() << "\" 2> \"" << errFile.string() << "\"\"";
#else
    cmd << "\"" << exePath << "\"";
    for (const auto& arg : args) {
        cmd << " \"" << arg << "\"";
    }
    cmd << " > \"" << outFile.string() << "\" 2> \"" << errFile.string() << "\"";
#endif

    int rawStatus = std::system(cmd.str().c_str());

    auto readAll = [](const std::filesystem::path& p) {
        std::ifstream f(p, std::ios::binary);
        std::ostringstream ss;
        ss << f.rdbuf();
        return ss.str();
    };

    ProcessResult res;
#ifdef _WIN32
    res.exitCode = rawStatus;
#else
    res.exitCode = (rawStatus != -1) ? (rawStatus >> 8) : -1;
#endif
    res.out = readAll(outFile.path());
    res.err = readAll(errFile.path());
    return res;
}

} // namespace test_support
