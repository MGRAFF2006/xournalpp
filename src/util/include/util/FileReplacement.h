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
 * If anything fails before, the old files stay. If only the names could not be flushed at the end, all is in place. All functions but discard() throw fs::filesystem_error.
 */
class FileReplacement {
public:
    FileReplacement() = default;
    ~FileReplacement() { discard(); }
    FileReplacement(const FileReplacement&) = delete;
    FileReplacement& operator=(const FileReplacement&) = delete;

    /// Where to write the new content of a file. A protected file is an error. With keepOld, the old one stays as .old~
    fs::path add(const fs::path& file, bool keepOld = false);
    /// Moves a file away that belongs to what is replaced, but is not to be lost
    void setAside(const fs::path& file);

    /// Waits until the disk has everything. commit() does it if it was not done before.
    void flush();
    /// Puts all files in their places, the one that was added last at the end. That one is never missing in between.
    void commit();
    /// Old files that commit() kept, under their new names
    const std::vector<fs::path>& getKept() const { return kept; }
    /// Other programs that save space may have replaced equal files beside this one with links to it. They get their
    /// own content again, so that this file can be changed or removed.
    static void releaseLinks(const fs::path& file);
    /// Removes what was written so far
    void discard() noexcept;

private:
    struct Entry {
        fs::path file;
        std::optional<fs::path> written;  ///< Nothing, if the file is only set aside
        bool keepOld = false;
        std::optional<fs::path> old;  ///< Where the old file is during commit()
    };
    std::vector<Entry> entries;
    std::vector<fs::path> kept;
    bool flushed = false;
};
