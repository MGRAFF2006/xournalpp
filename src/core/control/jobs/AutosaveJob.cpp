#include "AutosaveJob.h"

#include <system_error>  // for error_code

#include <glib.h>  // for g_message, g_warning

#include "control/Control.h"              // for Control
#include "control/jobs/Job.h"             // for JOB_TYPE_AUTOSAVE, JobType
#include "control/tools/TextEditor.h"     // for TextEditor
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
        takenBefore(control->getWindow()->getXournal()->getTakenCount()) {
    if (const auto* editor = control->getWindow()->getXournal()->getTextEditor()) {
        this->typed = editor->getSession().getTypedText();
        handler.setTypedText(this->typed);
    }
}

AutosaveJob::~AutosaveJob() = default;

void AutosaveJob::afterRun() {
    control->autosaveFinished();
    auto* undoRedo = control->getUndoRedoHandler();
    const auto* xournal = control->getWindow()->getXournal();
    const auto now = undoRedo->getPosition();
    if (now.document != this->position.document) {
        // It was closed meanwhile
        return;
    }
    this->error = handler.getErrorMessage();
    if (this->error.empty()) {
        if (xournal->holdsElements() || xournal->getTakenCount() != this->takenBefore) {
            // Some elements were in no layer and may be missing in this file. The one before has them. Try again next time.
            return;
        }
        if (this->typed.text && now.steps != this->position.steps) {
            // Editing ended, and undo may have changed the same text since. Try again next time.
            return;
        }
        handler.commit();
        this->error = handler.getErrorMessage();
        if (this->error.empty()) {
            control->setLastAutosaveFile(this->target, handler.getAttachments());
            control->setAutosavedTyping(this->typed);
            // The file may contain some of the changes since. Then it stands for no revision, so save again next time.
            undoRedo->documentAutosaved(now.steps == this->position.steps ? now.revision :
                                                                            UndoRedoHandler::UNKNOWN_REVISION);
            return;
        }
    }
    std::string msg = FS(_F("Error while autosaving: {1}") % this->error);
    XojMsgBox::showErrorToUser(control->getGtkWindow(), msg);
}

auto AutosaveJob::fileFor(fs::path note, uint64_t document) -> fs::path {
    if (note.empty()) {
        note = Util::getAutosaveFilepath();
        Util::clearExtensions(note);
    } else {
        note.replace_filename(fs::path(".") += note.filename());
        Util::clearExtensions(note);
        // The same note can be open in two windows
        note += "." + std::to_string(Util::getPid());
    }
    note += "-" + std::to_string(document);  // or be opened again in one
    note += ".autosave.xopp";
    return note;
}

void AutosaveJob::run() {
    Document* doc = control->getDocument();

    doc->lock_shared();
    // Closing a document changes this first and then waits for running jobs
    if (control->getUndoRedoHandler()->getDocumentId() != this->position.document) {
        doc->unlock_shared();
        callAfterRun();
        return;
    }
    const auto filepath = fileFor(doc->getFilepath(), this->position.document);

    handler.prepareSave(doc, filepath);
    doc->unlock_shared();

    g_message("%s", FS(_F("Autosaving to {1}") % filepath.string()).c_str());

    this->target = filepath;
    handler.write(this->target);

    doc->lock();
    handler.updateDocumentInfo(doc);
    doc->unlock();

    callAfterRun();
}

auto AutosaveJob::getType() -> JobType { return JOB_TYPE_AUTOSAVE; }
