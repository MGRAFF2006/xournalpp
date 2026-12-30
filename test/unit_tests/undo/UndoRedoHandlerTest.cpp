/*
 * Xournal++
 *
 * This file is part of the Xournal UnitTests
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#include <memory>
#include <string>

#include <gtest/gtest.h>

#include "undo/UndoRedoHandler.h"

namespace {
class Change: public UndoAction {
public:
    Change(): UndoAction("Change") {}
    bool undo(Control*) override { return true; }
    bool redo(Control*) override { return true; }
    std::string getText() override { return "Change"; }
};

class UndoRedoHandlerTest: public ::testing::Test {
protected:
    void change(int count = 1) {
        for (int i = 0; i < count; ++i) {
            handler.addUndoAction(std::make_unique<Change>());
        }
    }
    UndoRedoHandler handler{nullptr};
};
}  // namespace

TEST_F(UndoRedoHandlerTest, ComingBackToTheSavedStateIsNoChange) {
    EXPECT_FALSE(handler.isChanged());
    change(2);
    EXPECT_TRUE(handler.isChanged());
    handler.documentSaved();
    EXPECT_FALSE(handler.isChanged());
    handler.undo();
    EXPECT_TRUE(handler.isChanged());
    handler.redo();
    EXPECT_FALSE(handler.isChanged());
}

TEST_F(UndoRedoHandlerTest, StaysChangedWhenTheSavedStateLeftTheHistory) {
    change();
    handler.documentSaved();
    // New actions can get the address of deleted ones
    for (int i = 0; i < 1000; ++i) {
        change();
        ASSERT_TRUE(handler.isChanged()) << i;
        ASSERT_TRUE(handler.isChangedAutosave()) << i;
    }
}

TEST_F(UndoRedoHandlerTest, UndoingAllThatIsLeftIsNotTheBeginning) {
    change(500);
    while (handler.canUndo()) {
        handler.undo();
    }
    EXPECT_TRUE(handler.isChanged());
    EXPECT_TRUE(handler.isChangedAutosave());
    handler.documentSaved();
    EXPECT_FALSE(handler.isChanged());
    handler.redo();
    EXPECT_TRUE(handler.isChanged());
}

TEST_F(UndoRedoHandlerTest, AnotherChangeInsteadOfTheSavedOneIsAChange) {
    change();
    handler.documentSaved();
    for (int i = 0; i < 100; ++i) {
        handler.undo();
        change();
        ASSERT_TRUE(handler.isChanged());
    }
}

TEST_F(UndoRedoHandlerTest, AClearedHistoryIsAnotherDocument) {
    change(3);
    const auto before = handler.getPosition();
    handler.clearContents();
    EXPECT_FALSE(handler.isChanged());
    EXPECT_NE(handler.getPosition().document, before.document);
    EXPECT_NE(handler.getPosition().revision, before.revision);
}
