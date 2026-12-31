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
#include <vector>   // for vector

#include "Job.h"  // for Job, JobType
#include "filesystem.h"  // for path
#include "control/xojfile/SaveHandler.h"  // for SaveHandler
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

    JobType getType() override;

    /// Where the autosave of a note is, or of a new one if the path is empty
    static auto fileFor(fs::path note, uint64_t document) -> fs::path;

private:
    Control* control = nullptr;
    std::string error;

    // When the job was created
    UndoRedoHandler::Position position;
    size_t takenBefore;  ///< See XournalView::getTakenCount()
    fs::path target;
    bool isPdfMissing = false;
    SaveHandler handler{SaveHandler::AUTOSAVE};  ///< Removes what it wrote, unless that was committed
};
