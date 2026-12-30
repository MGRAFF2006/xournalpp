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

#include "Job.h"  // for Job, JobType
#include "filesystem.h"  // for path

class Control;
class UndoAction;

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

private:
    Control* control = nullptr;
    std::string error;

    const UndoAction* state;  ///< The last change when the job was created
    size_t takenBefore;       ///< See XournalView::getTakenCount()
    fs::path target;
    fs::path written;
};
