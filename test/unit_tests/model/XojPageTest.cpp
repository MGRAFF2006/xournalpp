#include <cairo.h>
#include <gtest/gtest.h>

#include "model/Layer.h"
#include "model/Link.h"
#include "model/PageType.h"
#include "model/XojPage.h"
#include "util/Color.h"

namespace {

TEST(XojPageTest, CopiedLinksKeepTheirAlignment) {
    XojPage page(500.0, 700.0);
    auto link = std::make_unique<Link>();
    link->setAlignment(TextAlignment::RIGHT);
    page.getSelectedLayer()->addElement(std::move(link));
    const XojPage copy(page);
    const auto* copied = dynamic_cast<const Link*>(copy.getLayersView()[0]->getElementsView()[0]);
    ASSERT_NE(copied, nullptr);
    EXPECT_EQ(copied->getAlignment(), TextAlignment::RIGHT);
}

TEST(XojPageHighlighterOperatorTest, DefaultPageUsesLightBackgroundOperator) {
    // XojPage defaults bgType to Lined and backgroundColor to Colors::white
    const XojPage page(500.0, 700.0);
    EXPECT_EQ(page.getHighlighterOperator(), CAIRO_OPERATOR_MULTIPLY);
}

TEST(XojPageHighlighterOperatorTest, StandardBackgroundColorSelectsOperatorByLuminance) {
    XojPage page(500.0, 700.0);
    page.setBackgroundType(PageType(PageTypeFormat::Plain));

    page.setBackgroundColor(Colors::black);
    EXPECT_EQ(page.getHighlighterOperator(), CAIRO_OPERATOR_SCREEN);

    page.setBackgroundColor(Colors::white);
    EXPECT_EQ(page.getHighlighterOperator(), CAIRO_OPERATOR_MULTIPLY);
}

TEST(XojPageHighlighterOperatorTest, PdfBackgroundForcesMultiplyEvenWithDarkColor) {
    XojPage page(500.0, 700.0);
    page.setBackgroundColor(Colors::black);
    page.setBackgroundPdfPageNr(0);

    EXPECT_EQ(page.getHighlighterOperator(), CAIRO_OPERATOR_MULTIPLY);
}

TEST(XojPageHighlighterOperatorTest, ImageBackgroundForcesMultiplyEvenWithDarkColor) {
    XojPage page(500.0, 700.0);
    page.setBackgroundColor(Colors::black);
    page.setBackgroundType(PageType(PageTypeFormat::Image));

    EXPECT_EQ(page.getHighlighterOperator(), CAIRO_OPERATOR_MULTIPLY);
}

TEST(XojPageHighlighterOperatorTest, SwitchingBackgroundTypesUpdatesOperator) {
    XojPage page(500.0, 700.0);
    page.setBackgroundColor(Colors::black);
    page.setBackgroundType(PageType(PageTypeFormat::Plain));
    EXPECT_EQ(page.getHighlighterOperator(), CAIRO_OPERATOR_SCREEN);

    page.setBackgroundType(PageType(PageTypeFormat::Image));
    EXPECT_EQ(page.getHighlighterOperator(), CAIRO_OPERATOR_MULTIPLY);

    page.setBackgroundType(PageType(PageTypeFormat::Graph));
    EXPECT_EQ(page.getHighlighterOperator(), CAIRO_OPERATOR_SCREEN);
}

}  // namespace

TEST(XojPage, CopyShowsTheSameLayers) {
    class Page: public XojPage {
    public:
        using XojPage::setLayerVisible;
        using XojPage::XojPage;
    };
    Page page(500.0, 700.0);
    page.getLayers().push_back(new Layer());
    page.setLayerVisible(0, false);
    page.setLayerVisible(1, false);
    page.setBackgroundName("Paper");
    const XojPage copy(page);
    EXPECT_FALSE(copy.isLayerVisible(0));
    EXPECT_FALSE(copy.isLayerVisible(1));
    EXPECT_TRUE(copy.isLayerVisible(2));
    EXPECT_EQ(copy.getBackgroundName(), "Paper");
}
