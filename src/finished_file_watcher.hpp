#pragma once
#include <chrono>
#include <filesystem>
#include <set>
#include <string>

#include "file_descriptor.hpp"

namespace shaketune {

class FinishedFileWatcher {
public:
    explicit FinishedFileWatcher(const std::filesystem::path& directory);
    void wait_until_written(const std::filesystem::path& file, std::chrono::milliseconds timeout);

private:
    void collect_finished_files();

    std::filesystem::path directory_;
    FileDescriptor inotify_;
    ReadinessWaiter waiter_;
    std::set<std::string> finished_file_names_;
};

}
