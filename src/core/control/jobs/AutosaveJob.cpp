#include "AutosaveJob.h"

#include <system_error>  // for error_code

#include <glib.h>  // for g_message, g_warning

#include "control/Control.h"              // for Control
#include "control/jobs/Job.h"             // for JOB_TYPE_AUTOSAVE, JobType
#include "control/xojfile/SaveHandler.h"  // for SaveHandler
#include "gui/MainWindow.h"               // for MainWindow
#include "gui/XournalView.h"              // for XournalView
#include "model/Document.h"               // for Document
#include "undo/UndoRedoHandler.h"         // for UndoRedoHandler
#include "util/PathUtil.h"                // for clearExtensions, getAutosav...
#include "util/XojMsgBox.h"               // for XojMsgBox
#include "util/i18n.h"                    // for FS, _F

#include "filesystem.h"  // for path

AutosaveJob::AutosaveJob(Control* control):
        control(control),
        state(control->getUndoRedoHandler()->getState()),
        takenBefore(control->getWindow()->getXournal()->getTakenCount()) {}

AutosaveJob::~AutosaveJob() = default;

void AutosaveJob::afterRun() {
    const auto* xournal = control->getWindow()->getXournal();
    if (this->error.empty() && (xournal->holdsElements() || xournal->getTakenCount() != this->takenBefore)) {
        // Some elements were in no layer and may be missing in this file. The one before has them. Try again next time.
        std::error_code ignored;
        fs::remove(this->written, ignored);
        return;
    }
    if (this->error.empty()) {
        try {
            if (fs::exists(this->target)) {
                fs::path swaptmpfile = this->target;
                swaptmpfile += u8".swap";
                Util::safeRenameFile(this->target, swaptmpfile);
                Util::safeRenameFile(this->written, this->target);
                // All went well, we can delete the old autosave file
                fs::remove(swaptmpfile);
            } else {
                Util::safeRenameFile(this->written, this->target);
            }
            control->setLastAutosaveFile(this->target);
            control->getUndoRedoHandler()->documentAutosaved(this->state);
            return;
        } catch (const fs::filesystem_error& e) {
            auto fmtstr = _F("Could not rename autosave file from \"{1}\" to \"{2}\": {3}");
            this->error = FS(fmtstr % this->written.u8string() % this->target.u8string() % e.what());
        }
    }
    std::string msg = FS(_F("Error while autosaving: {1}") % this->error);
    XojMsgBox::showErrorToUser(control->getGtkWindow(), msg);
}

void AutosaveJob::run() {
    SaveHandler handler;

    Document* doc = control->getDocument();

    doc->lock_shared();
    auto filepath = doc->getFilepath();

    if (filepath.empty()) {
        filepath = Util::getAutosaveFilepath();
    } else {
        filepath.replace_filename(fs::path(".") += filepath.filename());
    }
    Util::clearExtensions(filepath);
    filepath += ".autosave.xopp";

    handler.prepareSave(doc, filepath);
    doc->unlock_shared();

    g_message("%s", FS(_F("Autosaving to {1}") % filepath.string()).c_str());

    this->target = filepath;
    this->written = filepath;
    this->written += u8"~";
    handler.saveTo(this->written);

    doc->lock();
    handler.updateDocumentInfo(doc);
    doc->unlock();

    this->error = handler.getErrorMessage();
    callAfterRun();
}

auto AutosaveJob::getType() -> JobType { return JOB_TYPE_AUTOSAVE; }
