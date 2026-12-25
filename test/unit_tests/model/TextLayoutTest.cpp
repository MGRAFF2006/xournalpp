#include <cmath>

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
    page->firePageChanged();
    SearchControl search(page, {});
    size_t count = 0;
    XojPdfRectangle result;
    ASSERT_TRUE(search.search("word", 1, &count, &result));
    EXPECT_EQ(count, 2);
    drawing->move(200, 0);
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
    page.firePageChanged();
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
    page.firePageChanged();
    EXPECT_NE(text.createLayout().indexToPos(0).x, first.x);
    page.setBackgroundType(PageType(PageTypeFormat::Lined));
    page.firePageChanged();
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
    page.fireElementChanged(drawing);
    const auto wrapped = text.createLayout().indexToPos(0);
    EXPECT_GT(static_cast<double>(wrapped.x) / PANGO_SCALE, 110);
    drawing->move(180, 0);
    page.fireElementsChanged({drawing});
    EXPECT_EQ(text.createLayout().indexToPos(0).x, 0);
    drawing->move(-180, 0);
    page.firePageChanged();
    EXPECT_EQ(text.createLayout().indexToPos(0).x, wrapped.x);
    layer->setVisible(false);
    page.firePageChanged();
    EXPECT_EQ(text.createLayout().indexToPos(0).x, 0);
    layer->setVisible(true);
    page.firePageChanged();
    auto removed = layer->removeElement(drawing);
    Range dirty(70, 80, 180, 140);
    page.fireRangeChanged(dirty);
    EXPECT_EQ(text.createLayout().indexToPos(0).x, 0);
    layer->addElement(std::move(removed.e));
    xoj::util::Rectangle<double> dirtyRect{70, 80, 110, 60};
    page.fireRectChanged(dirtyRect);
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
