/*
 * Xournal++
 *
 * Autosave job
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <cstddef>  // for size_t
#include <string>   // for string
#include <utility>  // for pair
#include <vector>   // for vector

#include "Job.h"  // for Job, JobType
#include "filesystem.h"  // for path
#include "undo/UndoRedoHandler.h"  // for UndoRedoHandler

class Control;

class AutosaveJob: public Job {
public:
    /// To be created on the UI thread
    AutosaveJob(Control* control);

protected:
    ~AutosaveJob() override;

public:
    void run() override;
    void afterRun() override;
    /// Instead of afterRun(), if there is no time for it any more
    void discard();

    /// The files written beside a note, such as pictures behind pages, each with its name after that of the note
    static auto attachments(const fs::path& note) -> std::vector<std::pair<fs::path, std::string>>;

    JobType getType() override;

private:
    Control* control = nullptr;
    std::string error;

    // When the job was created
    UndoRedoHandler::Position position;
    size_t takenBefore;  ///< See XournalView::getTakenCount()
    fs::path target;
    fs::path written;
};
