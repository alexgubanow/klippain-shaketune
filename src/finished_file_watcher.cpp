#include "finished_file_watcher.hpp"

#include <fmt/format.h>
#include <sys/inotify.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstddef>
#include <cstring>
#include <stdexcept>

namespace shaketune {

FinishedFileWatcher::FinishedFileWatcher(const std::filesystem::path& directory)
    : directory_(directory),
      inotify_(::inotify_init1(IN_CLOEXEC | IN_NONBLOCK)),
      waiter_(inotify_) {
    if (::inotify_add_watch(inotify_.get(), directory.c_str(), IN_CLOSE_WRITE) < 0) {
        throw_system_error(fmt::format("cannot watch {}", directory.string()).c_str());
    }
}

void FinishedFileWatcher::wait_until_written(const std::filesystem::path& file,
                                             std::chrono::milliseconds timeout) {
    if (file.parent_path() != directory_) {
        throw std::runtime_error(
            fmt::format("{} is not in {}", file.string(), directory_.string()));
    }
    const std::chrono::steady_clock::time_point deadline =
        std::chrono::steady_clock::now() + timeout;
    while (!finished_file_names_.contains(file.filename().string())) {
        const std::chrono::milliseconds remaining =
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline -
                                                                  std::chrono::steady_clock::now());
        if (remaining.count() <= 0 || !waiter_.wait_until_readable(remaining)) {
            throw std::runtime_error(fmt::format("{} was not written in time", file.string()));
        }
        collect_finished_files();
    }
}

void FinishedFileWatcher::collect_finished_files() {
    std::array<char, 16384> buffer;
    const ssize_t byte_count = ::read(inotify_.get(), buffer.data(), buffer.size());
    if (byte_count < 0) {
        if (errno == EINTR || errno == EAGAIN) {
            return;
        }
        throw_system_error("cannot read file events");
    }
    std::size_t position = 0;
    while (position < static_cast<std::size_t>(byte_count)) {
        inotify_event event;
        std::memcpy(&event, buffer.data() + position, sizeof(event));
        if (event.mask & IN_Q_OVERFLOW) {
            throw std::runtime_error("too many files were written at once");
        }
        if (event.len > 0) {
            finished_file_names_.insert(buffer.data() + position + sizeof(event));
        }
        position += sizeof(event) + event.len;
    }
}

}
