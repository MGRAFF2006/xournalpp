#include "util/FileReplacement.h"

#include "util/PathUtil.h"
#include "util/Util.h"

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
static fs::path beside(const fs::path& file, const std::string& suffix) {
    fs::path res = file;
    res += suffix;
    for (int i = 2; fs::exists(fs::symlink_status(res)); ++i) {
        res = file;
        res += suffix + std::to_string(i);
    }
    return res;
}

/// Another window can write the same file at this moment
static std::string newSuffix() { return "." + std::to_string(Util::getPid()) + ".new~"; }

/// Without this, a power failure right after renaming could leave an empty file
static void writeToDisk(const fs::path& file, bool isFolder = false) {
#ifndef _WIN32
    const int fd = open(file.c_str(), O_RDONLY);
    const int error = fd < 0 || fsync(fd) != 0 ? errno : 0;
    const std::error_code reason(error, std::generic_category());
    // Some file systems cannot do it, and some folders may be written but not read
    const bool failed = error != 0 && error != EINVAL && error != ENOTSUP && error != ENOSYS &&
                        !(isFolder && (error == EPERM || error == EACCES));
    if (fd >= 0) {
        close(fd);
    }
    if (failed) {
        throw fs::filesystem_error("Could not write to disk", file, reason);
    }
#endif
}

fs::path FileReplacement::add(const fs::path& file, bool keepOld) {
    // A link is replaced itself. What it leads to belongs to others.
    if (const auto status = fs::symlink_status(file); fs::exists(status) && !fs::is_symlink(status)) {
        if (!fs::is_regular_file(status)) {
            throw fs::filesystem_error("Not a file", file, std::make_error_code(std::errc::is_a_directory));
        }
        // Renaming would not ask whether it may be changed
        if (!std::ofstream(file, std::ios::app)) {
            throw fs::filesystem_error("The file is protected", file, std::make_error_code(std::errc::permission_denied));
        }
    }
    entries.push_back({file, beside(file, newSuffix()), keepOld, std::nullopt});
    flushed = false;
    return *entries.back().written;
}

void FileReplacement::setAside(const fs::path& file) { entries.push_back({file, std::nullopt, true, std::nullopt}); }

void FileReplacement::flush() {
    for (const auto& e: entries) {
        if (e.written) {
            writeToDisk(*e.written);
        }
    }
    flushed = true;
}

void FileReplacement::commit() {
    if (entries.empty()) {
        return;
    }
    if (!flushed) {
        flush();
    }
    for (const auto& e: entries) {
        if (e.written) {
            if (const auto status = fs::symlink_status(e.file); fs::is_regular_file(status)) {
                std::error_code ignored;  // USB sticks and network folders often have none
                fs::permissions(*e.written, status.permissions(), ignored);
            }
        }
    }
    try {
        for (auto& e: entries) {
            const bool last = &e == &entries.back();
            if (!last && fs::exists(fs::symlink_status(e.file))) {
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
    const fs::path folder = entries.back().file.parent_path();
    std::error_code ignored;
    for (const auto& e: entries) {
        if (!e.old || e.old->empty()) {
            continue;
        }
        const auto hash = e.keepOld ? Util::contentHash(*e.old) : std::string();
        // If one cannot be read, they count as different
        if (e.keepOld && (hash.empty() || hash != Util::contentHash(e.file))) {
            kept.push_back(*e.old);
        } else {
            fs::remove(*e.old, ignored);
        }
    }
    entries.clear();
    writeToDisk(folder.empty() ? fs::path(".") : folder, /*isFolder=*/true);  // the new names
}

void FileReplacement::releaseLinks(const fs::path& file) {
    std::error_code failed;
    if (!fs::is_regular_file(fs::symlink_status(file, failed))) {
        return;
    }
    const auto folder = file.parent_path();
    std::vector<fs::path> links;
    for (fs::directory_iterator it(folder.empty() ? fs::path(".") : folder, failed), end; !failed && it != end;
         it.increment(failed)) {
        std::error_code ignored;
        if (it->is_symlink(ignored) && fs::equivalent(it->path(), file, ignored)) {
            links.push_back(it->path());
        }
    }
    for (const auto& link: links) {
        FileReplacement own;
        fs::copy_file(file, own.add(link));
        own.commit();
    }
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
