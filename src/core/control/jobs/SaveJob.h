/*
 * Xournal++
 *
 * A job which saves a Document
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <functional>
#include <optional>
#include <string>  // for string

#include "BlockingJob.h"  // for BlockingJob
#include "filesystem.h"  // for path

class Control;


class SaveJob: public BlockingJob {
public:
    SaveJob(Control* control, std::function<void(bool)> = [](bool) {});

protected:
    ~SaveJob() override;

public:
    void run() override;

    bool save();

    static void updatePreview(Control* control);

protected:
    void afterRun() override;

private:
    void hintAtOldVersions();

private:
    bool forNewerVersions = false;
    std::optional<fs::path> keptVersion;
    std::string lastError;
    /// Called after saving, with boolean parameter true on success, false on failure (error)
    std::function<void(bool)> callback;
};
