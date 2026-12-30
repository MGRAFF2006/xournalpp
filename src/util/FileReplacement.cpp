#include "util/FileReplacement.h"

#include <cerrno>        // for errno
#include <fstream>       // for ofstream
#include <ranges>        // for views::reverse
#include <string>        // for to_string
#include <system_error>  // for error_code

#ifndef _WIN32
#include <fcntl.h>   // for open
#include <unistd.h>  // for fsync, close
#endif

/// A name that is not taken
static fs::path beside(const fs::path& file, const char* suffix) {
    fs::path res = file;
    res += suffix;
    for (int i = 2; fs::exists(fs::symlink_status(res)); ++i) {
        res = file;
        res += suffix + std::to_string(i);
    }
    return res;
}

/// Without this, a power failure right after renaming could leave an empty file
static void writeToDisk(const fs::path& file) {
#ifndef _WIN32
    const int fd = open(file.c_str(), O_RDONLY);
    const bool failed = fd < 0 || (fsync(fd) != 0 && errno != EINVAL);  // EINVAL: the file system cannot do it
    const std::error_code reason(errno, std::generic_category());
    if (fd >= 0) {
        close(fd);
    }
    if (failed) {
        throw fs::filesystem_error("Could not write to disk", file, reason);
    }
#endif
}

fs::path FileReplacement::add(const fs::path& path) {
    const fs::path file = fs::is_symlink(fs::symlink_status(path)) ? fs::weakly_canonical(path) : path;
    if (fs::exists(file)) {
        if (!fs::is_regular_file(file)) {
            throw fs::filesystem_error("Not a file", file, std::make_error_code(std::errc::is_a_directory));
        }
        // Renaming would not ask whether it may be changed
        if (!std::ofstream(file, std::ios::app)) {
            throw fs::filesystem_error("The file is protected", file, std::make_error_code(std::errc::permission_denied));
        }
    }
    entries.push_back({file, beside(file, ".new~"), std::nullopt});
    return *entries.back().written;
}

void FileReplacement::setAside(const fs::path& file) { entries.push_back({file, std::nullopt, std::nullopt}); }

void FileReplacement::commit() {
    for (const auto& e: entries) {
        if (e.written) {
            if (fs::exists(e.file)) {
                fs::permissions(*e.written, fs::status(e.file).permissions());
            }
            writeToDisk(*e.written);
        }
    }
    try {
        for (auto& e: entries) {
            const bool last = &e == &entries.back();
            if (!last && fs::exists(e.file)) {
                const auto old = beside(e.file, ".old~");
                fs::rename(e.file, old);
                e.old = old;
            }
            if (e.written) {
                fs::rename(*e.written, e.file);
                e.written.reset();
                if (!e.old && !last) {
                    e.old = fs::path();  // There was none
                }
            }
        }
    } catch (const fs::filesystem_error&) {
        std::error_code ignored;
        for (auto& e: entries | std::views::reverse) {
            if (e.old) {
                if (e.old->empty()) {
                    fs::remove(e.file, ignored);
                } else {
                    fs::rename(*e.old, e.file, ignored);
                }
                e.old.reset();
            }
        }
        discard();
        throw;
    }
    std::error_code ignored;
    for (const auto& e: entries) {
        const bool wasReplaced = e.old && !e.old->empty() && fs::exists(e.file, ignored);
        if (wasReplaced) {
            fs::remove(*e.old, ignored);
        }
    }
    entries.clear();
}

void FileReplacement::discard() noexcept {
    std::error_code ignored;
    for (const auto& e: entries) {
        if (e.written) {
            fs::remove(*e.written, ignored);
        }
    }
    entries.clear();
}
