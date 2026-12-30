#include <chrono>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <pango/pangocairo.h>

#include "control/SearchControl.h"
#include "model/Stroke.h"
#include "model/TextLayout.h"
#include "model/XojPage.h"
#include "util/serializing/BinObjectEncoding.h"
#include "util/serializing/ObjectInputStream.h"
#include "util/serializing/ObjectOutputStream.h"

using xoj::util::Matrix;

TEST(TextLayout, SearchTracksReflowAndUnicodeOffsets) {
    auto page = std::make_shared<XojPage>(300, 600);
    auto text = std::make_unique<Text>();
    text->setText("word café word");
    text->setTransformation(Matrix::TRANSLATION(72, 92));
    text->setFollowPage(true);
    text->setFlowAroundDrawings(true);
    auto* layer = page->getSelectedLayer();
    layer->addElement(std::move(text));
    auto stroke = std::make_unique<Stroke>();
    stroke->setWidth(2);
    stroke->addPoint(Point(70, 80));
    stroke->addPoint(Point(180, 140));
    auto* drawing = stroke.get();
    layer->addElement(std::move(stroke));
    page->refreshTextLayout();
    SearchControl search(page, {});
    size_t count = 0;
    XojPdfRectangle result;
    ASSERT_TRUE(search.search("word", 1, &count, &result));
    EXPECT_EQ(count, 2);
    drawing->move(200, 0);
    page->refreshTextLayout();
    page->fireElementChanged(drawing);
    ASSERT_EQ(search.getResults().size(), 2);
    EXPECT_LT(search.getResults()[0].x1, result.x1);
    Text unicode;
    unicode.setText("İ word İ ΟΣ");
    EXPECT_EQ(unicode.findText("i").size(), 2);
    EXPECT_EQ(unicode.findText("ος").size(), 1);
}

TEST(TextLayout, RuledMarginsBaselinesAndReversiblePageSettings) {
    XojPage page(300, 600);
    auto owned = std::make_unique<Text>();
    auto& text = *owned;
    text.setFollowPage(true);
    text.setTransformation(Matrix::TRANSLATION(10, 92));
    text.setText("Words follow the lines and stay inside the page margin. ALongWordWithoutSpacesMustAlsoWrap.");
    page.getSelectedLayer()->addElement(std::move(owned));
    page.refreshTextLayout();
    auto layout = text.createLayout();
    auto font = text.createPangoLayout();
    const double baseline = static_cast<double>(pango_layout_get_baseline(font.get())) / PANGO_SCALE;
    for (size_t index = 0; index < text.getText().size(); ++index) {
        auto r = layout.indexToPos(static_cast<int>(index));
        const double rule = text.getOrigin().y + static_cast<double>(r.y) / PANGO_SCALE + baseline;
        EXPECT_NEAR(std::remainder(rule - 80, 24), 0, 0.002);
        EXPECT_GE(text.getOrigin().x + static_cast<double>(r.x) / PANGO_SCALE, 72 - 0.002);
        EXPECT_LE(text.getOrigin().x + static_cast<double>(r.x + r.width) / PANGO_SCALE, 280 + 0.002);
    }
    const auto first = layout.indexToPos(0);
    auto background = page.getBackgroundType();
    background.config = "r1=40,m1=-50";
    page.setBackgroundType(background);
    page.refreshTextLayout();
    EXPECT_NE(text.createLayout().indexToPos(0).x, first.x);
    page.setBackgroundType(PageType(PageTypeFormat::Lined));
    page.refreshTextLayout();
    const auto restored = text.createLayout().indexToPos(0);
    EXPECT_EQ(first.x, restored.x);
    EXPECT_EQ(first.y, restored.y);
    EXPECT_EQ(text.getOrigin().x, 10);
    EXPECT_EQ(text.getOrigin().y, 92);
}

TEST(TextLayout, DrawingMoveRemovalAndVisibilityReflowWithoutChangingText) {
    XojPage page(300, 600);
    auto owned = std::make_unique<Text>();
    auto& text = *owned;
    text.setFollowPage(true);
    text.setFlowAroundDrawings(true);
    text.setTransformation(Matrix::TRANSLATION(72, 92));
    text.setText("Some text wraps around a drawing, then returns to the full width below it.");
    auto* layer = page.getSelectedLayer();
    layer->addElement(std::move(owned));
    auto stroke = std::make_unique<Stroke>();
    stroke->setWidth(2);
    stroke->addPoint(Point(70, 80));
    stroke->addPoint(Point(180, 140));
    auto* drawing = stroke.get();
    layer->addElement(std::move(stroke));
    page.refreshTextLayout();
    const auto wrapped = text.createLayout().indexToPos(0);
    EXPECT_GT(static_cast<double>(wrapped.x) / PANGO_SCALE, 110);
    drawing->move(180, 0);
    page.refreshTextLayout();
    EXPECT_EQ(text.createLayout().indexToPos(0).x, 0);
    drawing->move(-180, 0);
    page.refreshTextLayout();
    EXPECT_EQ(text.createLayout().indexToPos(0).x, wrapped.x);
    layer->setVisible(false);
    page.refreshTextLayout();
    EXPECT_EQ(text.createLayout().indexToPos(0).x, 0);
    layer->setVisible(true);
    page.refreshTextLayout();
    auto removed = layer->removeElement(drawing);
    page.refreshTextLayout();
    EXPECT_EQ(text.createLayout().indexToPos(0).x, 0);
    layer->addElement(std::move(removed.e));
    page.refreshTextLayout();
    EXPECT_EQ(text.createLayout().indexToPos(0).x, wrapped.x);
    EXPECT_EQ(text.getText(), "Some text wraps around a drawing, then returns to the full width below it.");
}

TEST(TextLayout, Utf8CaretHitTestingAlignmentAndBlockedRows) {
    Text text;
    text.setWrap(150);
    text.setText("äöü hello\n\n世界 words\nمرحبا");
    for (auto alignment: {TextAlignment::LEFT, TextAlignment::CENTER, TextAlignment::RIGHT}) {
        text.setAlignment(alignment);
        auto source = text.createPangoLayout();
        pango_layout_set_text(source.get(), text.getText().c_str(), -1);
        TextLayout layout(source.get(), 150, 24, {{0, 0, 150, 48}});
        const auto first = layout.indexToPos(0);
        EXPECT_GE(first.y, 48 * PANGO_SCALE);
        int index = -1, trailing = -1;
        layout.xyToIndex(static_cast<double>(first.x + first.width / 4) / PANGO_SCALE,
                         static_cast<double>(first.y + first.height / 2) / PANGO_SCALE, index, trailing);
        EXPECT_EQ(index, 0);
        EXPECT_EQ(trailing, 0);
        int row, x;
        const int nextParagraph = static_cast<int>(text.getText().find("世界"));
        layout.indexToLineX(nextParagraph, row, x);
        ASSERT_TRUE(layout.lineXToIndex(row, x, index, trailing));
        EXPECT_EQ(index, nextParagraph);
        auto end = layout.indexToPos(static_cast<int>(text.getText().size()));
        EXPECT_GT(end.y, first.y);
    }
}

TEST(TextLayout, CloneAndInternalSerializationPreserveOptionalFlags) {
    for (bool follow: {false, true}) {
        for (bool flow: {false, true}) {
            Text original;
            original.setText("äöü\ntext");
            original.setFollowPage(follow);
            original.setFlowAroundDrawings(flow);
            original.setJustify(false);
            auto clone = original.cloneText();
            EXPECT_EQ(clone->getFollowPage(), follow);
            EXPECT_EQ(clone->getFlowAroundDrawings(), flow);
            ObjectOutputStream out(new BinObjectEncoding);
            original.serialize(out);
            auto* data = out.stealData();
            ObjectInputStream in;
            ASSERT_TRUE(in.read(data->str, data->len));
            Text restored;
            restored.readSerialized(in);
            g_string_free(data, true);
            EXPECT_EQ(restored.getText(), original.getText());
            EXPECT_EQ(restored.getFollowPage(), follow);
            EXPECT_EQ(restored.getFlowAroundDrawings(), flow);
            EXPECT_FALSE(restored.getJustify());
        }
    }
}

/// Byte offsets at which rows begin
static auto rowStarts(const TextLayout& layout, const std::string& text) -> std::vector<int> {
    std::vector<int> starts;
    int last = -1;
    for (int i = 0; i <= static_cast<int>(text.size()); ++i) {
        int row, x;
        layout.indexToLineX(i, row, x);
        if (row != last) {
            starts.push_back(i);
            last = row;
        }
    }
    return starts;
}

TEST(TextLayout, AlwaysEndsBelowASlantedDrawing) {
    // Rounding made the row below this stroke the blocked one again
    for (double y = 280; y < 282; y += 0.05) {
        XojPage page(300, 600);
        PageType type(PageTypeFormat::Lined);
        type.config = "r1=24.2";
        page.setBackgroundType(type);
        auto owned = std::make_unique<Text>();
        auto& text = *owned;
        text.setText("Some words that have to find a place below the drawing.");
        text.setTransformation(Matrix::TRANSLATION(72, 68));
        text.setFollowPage(true);
        text.setFlowAroundDrawings(true);
        page.getSelectedLayer()->addElement(std::move(owned));
        auto stroke = std::make_unique<Stroke>();
        stroke->setWidth(2);
        stroke->addPoint(Point(70, 60));
        stroke->addPoint(Point(285, y));
        const double bottom = stroke->getBoundingBox().y + stroke->getBoundingBox().height;
        page.getSelectedLayer()->addElement(std::move(stroke));
        page.refreshTextLayout();
        EXPECT_GT(text.getOrigin().y + static_cast<double>(text.createLayout().indexToPos(0).y) / PANGO_SCALE,
                  bottom - 1);
    }
}

TEST(TextLayout, EndsWhereThereIsNoPlace) {
    Text text;
    text.setText("Nowhere to go");
    text.setWrap(100);
    auto source = text.createPangoLayout();
    pango_layout_set_text(source.get(), text.getText().c_str(), -1);
    const double endless = std::numeric_limits<double>::infinity();
    TextLayout(source.get(), 100, 24, {{0, 0, 100, endless}}).getBoxes();
    TextLayout(source.get(), 100, 24, {{0, 0, 100, 1e300}}).getBoxes();
}

TEST(TextLayout, BreaksRowsWherePangoDoes) {
    std::string words;
    for (int i = 0; i < 700; ++i) {
        words += std::string(1 + static_cast<size_t>(i * 7 % 11), static_cast<char>('a' + i % 26)) + (i % 40 == 39 ? "\n" : " ");
    }
    for (const std::string& content:
         {words, std::string("a\n\nb\n"), std::string("\n"), std::string(""), std::string(3000, 'x'),
          std::string("Größenmaßstäbe für überlange Donaudampfschifffahrtsgesellschaften, 世界世界世界世界世界世界世界")}) {
        for (double width: {24., 90., 508.}) {
            Text text;
            text.setText(content);
            text.setWrap(width);
            auto source = text.createPangoLayout();
            pango_layout_set_wrap(source.get(), PANGO_WRAP_WORD_CHAR);
            pango_layout_set_text(source.get(), content.c_str(), -1);
            std::vector<int> expected;
            for (int i = 0; auto* line = pango_layout_get_line_readonly(source.get(), i); ++i) {
                expected.push_back(line->start_index);
            }
            const TextLayout layout(source.get(), width, 24, {});
            EXPECT_EQ(rowStarts(layout, content), expected) << content.substr(0, 20) << " at width " << width;
            for (size_t row = 0; row < expected.size(); ++row) {
                const int middle =
                        expected[row] + pango_layout_get_line_readonly(source.get(), static_cast<int>(row))->length / 2;
                PangoRectangle pos;
                pango_layout_index_to_pos(source.get(), middle, &pos);
                EXPECT_NEAR(layout.indexToPos(middle).x, pos.x, 0.1 * PANGO_SCALE);
                EXPECT_EQ(layout.indexToPos(middle).y, static_cast<int>(row) * 24 * PANGO_SCALE);
            }
        }
    }
}

TEST(TextLayout, LongParagraphsStayQuick) {
    Text text;
    std::string content;
    while (content.size() < 30000) {
        content += "ordinary words ";
    }
    text.setText(content);
    text.setWrap(24);
    auto source = text.createPangoLayout();
    pango_layout_set_text(source.get(), content.c_str(), -1);
    const auto start = std::chrono::steady_clock::now();
    TextLayout layout(source.get(), 24, 24, {});
    // Shaping the rest of the paragraph for every row took minutes, and shaping something for every row still seconds
    EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(5));
}

TEST(TextLayout, PageLeavesTheUsersWidthAlone) {
    for (double width: {Text::NO_WRAP, 110.}) {
        for (bool flow: {false, true}) {
            XojPage page(600, 800);
            page.setBackgroundType(PageType(PageTypeFormat::Plain));
            auto owned = std::make_unique<Text>();
            auto& text = *owned;
            text.setText("Words that need more than one row if there is only little space on the page for them.");
            text.setTransformation(Matrix::TRANSLATION(100, 100));
            text.setWrap(width);
            text.setFollowPage(true);
            text.setFlowAroundDrawings(flow);
            page.getSelectedLayer()->addElement(std::move(owned));
            page.refreshTextLayout();
            const auto before = text.getBoundingBox();

            page.setBackgroundType(PageType(PageTypeFormat::Lined));
            page.refreshTextLayout();
            EXPECT_EQ(text.getWrap(), width);
            EXPECT_NE(text.getBoundingBox(), before);

            page.setBackgroundType(PageType(PageTypeFormat::Plain));
            page.refreshTextLayout();
            EXPECT_EQ(text.getWrap(), width);
            EXPECT_EQ(text.getBoundingBox(), before);
        }
    }
}

TEST(TextLayout, LeavingThePageKeepsWhatIsVisible) {
    XojPage page(300, 600);
    auto owned = std::make_unique<Text>();
    auto& text = *owned;
    text.setText("Words follow the lines and stay inside the page margin.");
    text.setTransformation(Matrix::TRANSLATION(10, 90));
    text.setFollowPage(true);
    page.getSelectedLayer()->addElement(std::move(owned));
    page.refreshTextLayout();
    const auto before = text.getBoundingBox();
    text.setFollowPage(false);
    page.refreshTextLayout();
    EXPECT_NEAR(text.getBoundingBox().x, before.x, 1e-3);
    EXPECT_NEAR(text.getBoundingBox().y, before.y, 1e-3);
    EXPECT_NEAR(text.getBoundingBox().width, before.width, 1e-3);
}

TEST(TextLayout, SquashedTextComesToRest) {
    for (const auto& matrix:
         {Matrix{1, 0, 0, 0, {50, 80}}, Matrix{0, 0, 0, 0, {50, 80}}, Matrix{1, 2, 2, 4, {50, 80}}}) {
        XojPage page(600, 800);
        auto text = std::make_unique<Text>();
        text->setText("Nothing to see");
        text->setTransformation(matrix);
        text->setFollowPage(true);
        text->setFlowAroundDrawings(true);
        page.getSelectedLayer()->addElement(std::move(text));
        auto stroke = std::make_unique<Stroke>();
        stroke->addPoint(Point(70, 60));
        stroke->addPoint(Point(285, 100));
        page.getSelectedLayer()->addElement(std::move(stroke));
        page.refreshTextLayout();
        EXPECT_FALSE(page.refreshTextLayout());
    }
}

TEST(TextLayout, SearchHandlesCharactersThatChangeLength) {
    Text text;
    text.setText("I\u0301x stra\u00dfe \u0130x");
    EXPECT_EQ(text.findText("x").size(), 2);
    EXPECT_EQ(text.findText("STRASSE").size(), 1);
    EXPECT_EQ(text.findText("nothing").size(), 0);
}

TEST(TextLayout, SearchStaysClosedAndKeepsItsHighlight) {
    auto page = std::make_shared<XojPage>(300, 600);
    auto add = [&](const char* words, double y) {
        auto text = std::make_unique<Text>();
        text->setText(words);
        text->setTransformation(Matrix::TRANSLATION(72, y));
        page->getSelectedLayer()->addElement(std::move(text));
        page->firePageChanged();
    };
    add("word word", 100);
    SearchControl search(page, {});
    size_t count = 0;
    XojPdfRectangle second;
    ASSERT_TRUE(search.search("word", 2, &count, &second));
    add("other", 200);
    ASSERT_NE(search.getHighlightRect(), nullptr);
    EXPECT_EQ(search.getHighlightRect()->x1, second.x1);

    EXPECT_FALSE(search.search("absent", 1, &count, &second));
    search.search("", 0, nullptr, nullptr);
    add("absent", 300);
    EXPECT_TRUE(search.getResults().empty());
}

TEST(TextLayout, ManyChangesCostOneSearch) {
    auto page = std::make_shared<XojPage>(300, 600);
    std::string content;
    while (content.size() < 2000) {
        content += "ordinary words ";
    }
    auto text = std::make_unique<Text>();
    text->setText(content);
    text->setTransformation(Matrix::TRANSLATION(72, 92));
    text->setFollowPage(true);
    const auto* element = text.get();
    page->getSelectedLayer()->addElement(std::move(text));
    page->refreshTextLayout();
    SearchControl search(page, {});
    size_t count = 0;
    XojPdfRectangle result;
    ASSERT_TRUE(search.search("words", 3, &count, &result));
    auto time = [&](int changes) {
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < changes; ++i) {
            page->fireElementChanged(element);
        }
        EXPECT_EQ(search.getResults().size(), count);
        return std::chrono::steady_clock::now() - start;
    };
    const auto once = time(1);
    EXPECT_LT(time(200), 50 * once);
    ASSERT_NE(search.getHighlightRect(), nullptr);
    EXPECT_EQ(search.getHighlightRect()->x1, result.x1);

    page->getLayers().front()->setVisible(false);
    page->firePageChanged();
    EXPECT_TRUE(search.getResults().empty());
    EXPECT_EQ(search.getHighlightRect(), nullptr);
}
