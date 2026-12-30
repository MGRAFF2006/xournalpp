/*
 * Xournal++
 *
 * Replaces files that belong together, all or none
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <optional>  // for optional
#include <vector>    // for vector

#include "filesystem.h"  // for path

/**
 * New contents are written beside the old files, and take their places only once all of them are complete.
 * If anything fails before, the old files stay. All functions but discard() throw fs::filesystem_error.
 */
class FileReplacement {
public:
    FileReplacement() = default;
    ~FileReplacement() { discard(); }
    FileReplacement(const FileReplacement&) = delete;
    FileReplacement& operator=(const FileReplacement&) = delete;

    /// Where to write the new content of a file. A link is followed. A protected file is an error.
    fs::path add(const fs::path& file);
    /// Moves a file away that belongs to what is replaced, but is not to be lost
    void setAside(const fs::path& file);

    /// Puts all files in their places, the one that was added last at the end. That one is never missing in between.
    void commit();
    /// Removes what was written so far
    void discard() noexcept;

private:
    struct Entry {
        fs::path file;
        std::optional<fs::path> written;  ///< Nothing, if the file is only set aside
        std::optional<fs::path> old;      ///< Where the old file is during commit()
    };
    std::vector<Entry> entries;
};
