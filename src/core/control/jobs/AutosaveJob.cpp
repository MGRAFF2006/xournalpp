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
        position(control->getUndoRedoHandler()->getPosition()),
        takenBefore(control->getWindow()->getXournal()->getTakenCount()) {}

AutosaveJob::~AutosaveJob() = default;

auto AutosaveJob::published(const fs::path& attachment) const -> fs::path {
    // Pictures were written beside the temporary file, the PDF is where it belongs
    const auto prefix = this->written.string() + ".";
    const auto name = attachment.string();
    return name.starts_with(prefix) ? fs::path(this->target.string() + "." + name.substr(prefix.size())) : attachment;
}

void AutosaveJob::discard() {
    if (this->written.empty()) {
        return;
    }
    std::error_code ignored;
    fs::remove(this->written, ignored);
    const bool pdfIsUsed = fs::exists(this->target, ignored);
    for (const auto& file: this->attachments) {
        if (published(file) != file || !pdfIsUsed) {
            fs::remove(file, ignored);
        }
    }
}

void AutosaveJob::afterRun() {
    control->autosaveFinished();
    auto* undoRedo = control->getUndoRedoHandler();
    const auto* xournal = control->getWindow()->getXournal();
    const auto now = undoRedo->getPosition();
    if (now.document != this->position.document) {
        // It was closed meanwhile
        discard();
        return;
    }
    if (this->error.empty()) {
        if (xournal->holdsElements() || xournal->getTakenCount() != this->takenBefore) {
            // Some elements were in no layer and may be missing in this file. The one before has them. Try again next time.
            discard();
            return;
        }
        std::error_code failed;
        std::vector<fs::path> beside;
        for (const auto& file: this->attachments) {
            beside.push_back(published(file));
            if (beside.back() != file) {
                fs::rename(file, beside.back(), failed);
            }
            if (failed) {
                break;
            }
        }
        if (!failed) {
            fs::rename(this->written, this->target, failed);  // Replaces the one before in one go
        }
        if (!failed) {
            control->setLastAutosaveFile(this->target, std::move(beside));
            // The file may contain some of the changes since. Then it stands for no revision, so save again next time.
            undoRedo->documentAutosaved(now.steps == this->position.steps ? now.revision :
                                                                            UndoRedoHandler::UNKNOWN_REVISION);
            return;
        }
        this->error = FS(_F("Could not rename autosave file from \"{1}\" to \"{2}\": {3}") % this->written.u8string() %
                         this->target.u8string() % failed.message());
    }
    discard();
    std::string msg = FS(_F("Error while autosaving: {1}") % this->error);
    XojMsgBox::showErrorToUser(control->getGtkWindow(), msg);
}

void AutosaveJob::run() {
    SaveHandler handler(/*forRecovery=*/true);

    Document* doc = control->getDocument();

    doc->lock_shared();
    // Closing a document changes this first and then waits for running jobs
    if (control->getUndoRedoHandler()->getDocumentId() != this->position.document) {
        doc->unlock_shared();
        callAfterRun();
        return;
    }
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

    this->attachments = handler.getAttachments();
    this->error = handler.getErrorMessage();
    callAfterRun();
}

auto AutosaveJob::getType() -> JobType { return JOB_TYPE_AUTOSAVE; }
