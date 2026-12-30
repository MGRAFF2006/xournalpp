/*
 * Xournal++
 *
 * Handles Undo and Redo
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <atomic>   // for atomic
#include <cstdint>  // for uint64_t
#include <string>  // for string
#include <vector>  // for vector

#include "model/PageRef.h"  // for PageRef

#include "UndoAction.h"  // for UndoActionPtr

class Control;

class UndoRedoListener {
public:
    virtual void undoRedoChanged() = 0;
    virtual void undoRedoPageChanged(PageRef page) = 0;

    virtual ~UndoRedoListener() = default;
};

class UndoRedoHandler {
public:
    explicit UndoRedoHandler(Control* control);
    virtual ~UndoRedoHandler();

    void undo();
    void redo();

    bool canUndo();
    bool canRedo();

    void addUndoAction(UndoActionPtr action);

    std::string undoDescription();
    std::string redoDescription();

    void clearContents();

    void fireUpdateUndoRedoButtons(const std::vector<PageRef>& pages);
    void addUndoRedoListener(UndoRedoListener* listener);

    bool isChanged();
    bool isChangedAutosave();
    struct Position {
        uint64_t document;  ///< Differs after clearContents()
        uint64_t revision;  ///< Stands for one content of the document. Never used for another one.
        uint64_t steps;     ///< Grows with every change, undo and redo
    };
    Position getPosition() const { return {document, currentRevision(), steps}; }
    /// Position::document, also for other threads
    uint64_t getDocumentId() const { return document; }
    static constexpr uint64_t UNKNOWN_REVISION = 0;
    void documentAutosaved(uint64_t revision);
    void documentSaved();

private:
    uint64_t currentRevision() const;
    void clearRedo();
    void printContents();

private:
    /// A circular buffer, with an extra head indicating undone operations
    struct UndoStack {
        UndoStack();

    private:
        std::vector<UndoActionPtr> operations;

    public:
        using iterator = decltype(operations)::iterator;

        // the undo part is [start, head), the redo part is [head, end)
        iterator start;  ///< oldest operation in the stack. Will get overriden upon overflow
        iterator head;   ///< either end or first undone operation. == next(most recent not-undone operation)
        iterator end;    ///< past the last operation (done or undone alike)

        iterator next(iterator it);        ///< next, going back to operations.begin() if end() is reached
        iterator prev(iterator it);        ///< prev, going back to std::prev(operations.end()) if at begin()
        const UndoAction* last() const;  ///< most recent not-undone operation, or null
    };
    UndoStack stack;

    // Addresses of actions would not do, as new actions can get those of deleted ones
    uint64_t lastRevision = 1;
    uint64_t oldestRevision = 1;  ///< With everything undone that can be undone
    uint64_t savedRevision = 1;
    uint64_t autosavedRevision = 1;
    std::atomic<uint64_t> document = 0;
    uint64_t steps = 0;

    std::vector<UndoRedoListener*> listener;

    Control* control = nullptr;
};
