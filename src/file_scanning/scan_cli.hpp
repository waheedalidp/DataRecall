#pragma once

#include <csignal>
#include <filesystem>
#include <string>

namespace datarecall {

class CliCancellation {
public:
    CliCancellation();
    ~CliCancellation();
    bool requested() const noexcept;
    CliCancellation(const CliCancellation&) = delete;
    CliCancellation& operator=(const CliCancellation&) = delete;

private:
    void (*previous_)(int);
};

std::string quotedPath(const std::string& path);
int runScan(const std::filesystem::path& root);

}  // namespace datarecall
