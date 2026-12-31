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
#include <vector>

#include <gtest/gtest.h>

#include "control/tools/TextSession.h"
#include "control/xojfile/LoadHandler.h"
#include "control/xojfile/SaveHandler.h"
#include "model/Document.h"
#include "model/DocumentHandler.h"
#include "model/Layer.h"
#include "model/Stroke.h"
#include "model/Text.h"
#include "model/XojPage.h"
#include "undo/UndoAction.h"
#include "util/Matrix.h"
#include "util/PathUtil.h"

class TextSessionTest: public ::testing::Test {
protected:
    Text* add(const std::string& content, double x, double y) {
        auto text = std::make_unique<Text>();
        text->setText(content);
        text->setTransformation(xoj::util::Matrix::TRANSLATION(x, y));
        auto* res = text.get();
        layer->addElement(std::move(text));
        return res;
    }
    TextSession edit(Text* text) { return TextSession(page, text, Colors::gray); }
    /// Middle of the cursor on the page
    static xoj::util::Point<double> cursorOnPage(const TextSession& s) {
        const auto box = s.getText().getTransformation() * xoj::util::Rectangle<double>(s.getCursorBox(false));
        return {box.x, box.y + box.height / 2};
    }

    DocumentHandler handler;
    Document doc{&handler};
    PageRef page = std::make_shared<XojPage>(595, 842);
    Layer* layer = page->getSelectedLayer();
};

TEST_F(TextSessionTest, FindsTheUppermostText) {
    add("below", 50, 50);
    auto* above = add("above", 50, 50);
    EXPECT_EQ(TextSession::findText(page, 55, 55), above);
    EXPECT_EQ(TextSession::findText(page, 400, 400), nullptr);
}

TEST_F(TextSessionTest, WithoutChangesNothingCanBeUndone) {
    auto* text = add("same", 50, 50);
    auto session = edit(text);
    EXPECT_TRUE(text->isInEditing());
    session.setContent("other");
    session.setContent("same");
    EXPECT_EQ(session.finish(doc), nullptr);
    EXPECT_FALSE(text->isInEditing());
    ASSERT_EQ(layer->getElementsView().size(), 1);
    EXPECT_EQ(layer->getElementsView()[0], text);
}

TEST_F(TextSessionTest, ReplacesTheOldText) {
    auto* text = add("old", 50, 50);
    auto session = edit(text);
    session.setContent("new");
    auto undo = session.finish(doc);
    ASSERT_NE(undo, nullptr);
    ASSERT_EQ(layer->getElementsView().size(), 1);
    EXPECT_EQ(dynamic_cast<const Text*>(layer->getElementsView()[0])->getText(), "new");
    EXPECT_FALSE(text->isInEditing()) << "undoing would bring back an invisible text";
}

TEST_F(TextSessionTest, RemovesATextThatBecameEmpty) {
    auto* text = add("old", 50, 50);
    auto session = edit(text);
    session.setContent("");
    auto undo = session.finish(doc);
    ASSERT_NE(undo, nullptr);
    EXPECT_EQ(layer->getElementsView().size(), 0);
    EXPECT_FALSE(text->isInEditing()) << "undoing would bring back an invisible text";
}

TEST_F(TextSessionTest, ANewEmptyTextLeavesNoTrace) {
    TextSession session(page, std::make_unique<Text>(), Colors::gray);
    EXPECT_EQ(session.finish(doc), nullptr);
    EXPECT_EQ(layer->getElementsView().size(), 0);
}

TEST_F(TextSessionTest, SurvivesThatTheOldTextIsGone) {
    auto* text = add("old", 50, 50);
    auto session = edit(text);
    session.setContent("new");
    layer->removeElement(text);
    EXPECT_NE(session.finish(doc), nullptr);
    ASSERT_EQ(layer->getElementsView().size(), 1);
}

TEST_F(TextSessionTest, FindsThePlaceOfEachCharacter) {
    const std::string content = "aä€𝄞 b\nzweite Zeile";
    auto session = edit(add(content, 50, 70));
    for (const char* p = content.c_str(); *p; p = g_utf8_next_char(p)) {
        const int place = static_cast<int>(p - content.c_str());
        session.setCursor(place, place);
        const auto at = cursorOnPage(session);
        EXPECT_EQ(session.findPlace(at.x + 0.01, at.y), place);
    }
}

TEST_F(TextSessionTest, PreeditIsShownButNotPartOfTheText) {
    auto session = edit(add("abcd", 50, 70));
    session.setCursor(2, 2);
    session.setPreedit("éé", {}, 2);
    EXPECT_STREQ(pango_layout_get_text(session.getPangoLayout()), "abéécd");
    EXPECT_EQ(session.getContent(), "abcd");
    const auto inside = cursorOnPage(session);
    EXPECT_EQ(session.findPlace(inside.x, inside.y), 2);
    // Behind it, places count without it
    EXPECT_EQ(session.findPlace(session.getBounds().maxX + 5, inside.y), 4);
    session.setPreedit("", {}, 0);
    EXPECT_STREQ(pango_layout_get_text(session.getPangoLayout()), "abcd");
}

TEST_F(TextSessionTest, MovingThroughAShortLineKeepsTheAbscissa) {
    const std::string content = "0123456789\nx\n0123456789";
    auto session = edit(add(content, 50, 70));
    session.setCursor(8, 8);
    session.rememberLine();
    EXPECT_FALSE(session.moveLines(-1).has_value());
    EXPECT_EQ(session.moveLines(1), 12);
    EXPECT_EQ(session.moveLines(1), 13 + 8);
    EXPECT_FALSE(session.moveLines(1).has_value());
    EXPECT_EQ(session.moveLines(-2), 8);
}

TEST_F(TextSessionTest, SelectionDoesNotMoveAnything) {
    auto session = edit(add("some words", 50, 70));
    const auto before = session.getBounds();
    session.setCursor(4, 0);
    EXPECT_EQ(session.getBounds().maxX, before.maxX);
    PangoAttrList* attributes = pango_layout_get_attributes(session.getPangoLayout());
    ASSERT_NE(attributes, nullptr);
    GSList* list = pango_attr_list_get_attributes(attributes);
    ASSERT_EQ(g_slist_length(list), 1);
    const auto* background = static_cast<PangoAttribute*>(list->data);
    EXPECT_EQ(background->start_index, 0);
    EXPECT_EQ(background->end_index, 4);
    g_slist_free_full(list, [](gpointer a) { pango_attribute_destroy(static_cast<PangoAttribute*>(a)); });
}

TEST_F(TextSessionTest, CursorMovesAfterDrawing) {
    // Drawing changes the Pango context, which makes rows that were laid out before invalid
    auto text = std::make_unique<Text>();
    text->setFont(XojFont("Sans", 12));
    text->setTransformation(xoj::util::Matrix::TRANSLATION(10, 25));
    text->setFollowPage(true);
    TextSession session(page, std::move(text), Colors::gray);
    std::string content;
    for (int i = 0; i < 40; ++i) {
        content += "lecture ";
    }
    session.setContent(content);
    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 800, 1100);
    cairo_t* cr = cairo_create(surface);
    double x = -1;
    for (const double zoom: {1.0, 1.25, 1.0}) {
        cairo_identity_matrix(cr);
        cairo_scale(cr, zoom, zoom);
        session.draw(cr);
        for (int place = 0; place < 20; ++place) {
            session.setCursor(place, place);
            session.rememberLine();
            const auto box = session.getCursorBox(false);
            EXPECT_TRUE(place == 0 || box.minX > x);
            x = box.minX;
        }
        EXPECT_TRUE(session.moveLines(1).has_value());
        session.draw(cr);
    }
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
}

TEST_F(TextSessionTest, ScaledTextAroundDrawingsStaysOnThePage) {
    auto text = std::make_unique<Text>();
    std::string content;
    for (int i = 0; i < 40; ++i) {
        content += "lecture ";
    }
    text->setText(content);
    text->setFlowAroundDrawings(true);
    text->setTransformation({2, 0, 0, 2, {50, 80}});
    text->updateLayoutContext(*page);
    EXPECT_LE(text->getBoundingBox().x + text->getBoundingBox().width, page->getWidth());
}

TEST_F(TextSessionTest, FollowsDrawingsWhileEditing) {
    auto text = std::make_unique<Text>();
    text->setTransformation(xoj::util::Matrix::TRANSLATION(50, 70));
    text->setFlowAroundDrawings(true);
    TextSession session(page, std::move(text), Colors::gray);
    session.setContent("around");
    const auto before = session.getCursorBox(false);
    auto stroke = std::make_unique<Stroke>();
    stroke->setWidth(2);
    stroke->addPoint(Point(40, 60));
    stroke->addPoint(Point(200, 120));
    layer->addElement(std::move(stroke));
    EXPECT_TRUE(session.pageChanged());
    EXPECT_GT(session.getCursorBox(false).minX, before.minX);
    EXPECT_FALSE(session.pageChanged());
}

class TypedTextTest: public TextSessionTest {
protected:
    /// The texts of a recovery file that is written now
    std::vector<std::string> recover(const TypedText& typed) {
        const auto file = Util::getTmpDirSubfolder("typed-text") / "recovery.xopp";
        SaveHandler saver(SaveHandler::AUTOSAVE);
        saver.setTypedText(typed);
        saver.prepareSave(&doc, file);
        saver.saveTo(file);
        EXPECT_EQ(saver.getErrorMessage(), "");
        LoadHandler loader;
        const auto loaded = loader.loadDocument(file);
        std::vector<std::string> res;
        for (const auto& e: loaded->getPage(0)->getSelectedLayer()->getElementsView()) {
            res.push_back(dynamic_cast<const Text*>(e)->getText());
        }
        return res;
    }
    void SetUp() override { doc.addPage(page); }
    using Texts = std::vector<std::string>;
};

TEST_F(TypedTextTest, RecoveryFilesHaveANewText) {
    add("there", 50, 50);
    TextSession session(page, std::make_unique<Text>(), Colors::gray);
    EXPECT_EQ(session.getTypedText().text, nullptr);
    session.setContent("typing");
    const auto typed = session.getTypedText();
    EXPECT_EQ(recover(typed), Texts({"there", "typing"}));
    EXPECT_EQ(layer->getElementsView().size(), 1) << "the page has to stay as it is";
    // Editing ended just before the file is written
    ASSERT_NE(session.finish(doc), nullptr);
    EXPECT_EQ(recover(typed), Texts({"there", "typing"}));
}

TEST_F(TypedTextTest, RecoveryFilesHaveAChangedTextOnce) {
    auto* text = add("old", 50, 50);
    auto session = edit(text);
    EXPECT_EQ(session.getTypedText().text, nullptr) << "nothing changed yet";
    session.setContent("new");
    const auto typed = session.getTypedText();
    EXPECT_EQ(recover(typed), Texts({"new"}));
    EXPECT_EQ(text->getText(), "old");
    session.setContent("");
    EXPECT_EQ(recover(session.getTypedText()), Texts());
    session.setContent("new");
    const auto undo = session.finish(doc);
    EXPECT_EQ(recover(typed), Texts({"new"}));
}
