/*
 * Xournal++
 *
 * This file is part of the Xournal UnitTests
 *
 * @license GNU GPLv2 or later
 */

#include <cmath>
#include <cstring>
#include <vector>

#include <config-test.h>
#include <gtest/gtest.h>

#include "control/xojfile/LoadHandler.h"
#include "model/Document.h"
#include "model/Layer.h"
#include "model/Stroke.h"
#include "model/XojPage.h"
#include "util/Range.h"
#include "view/DocumentView.h"
#include "view/Mask.h"

/// The pixels of a page, drawn as the render job does
static auto draw(const PageRef& page, double zoom, int dpiScale, unsigned int threads) -> std::vector<unsigned char> {
    xoj::view::Mask mask(dpiScale, Range(0, 0, page->getWidth(), page->getHeight()), zoom, CAIRO_CONTENT_COLOR_ALPHA);
    DocumentView view;
    view.setThreadCount(threads);
    view.drawPage(page, mask.get(), false);
    auto* surface = cairo_get_target(mask.get());
    cairo_surface_flush(surface);
    const auto* data = cairo_image_surface_get_data(surface);
    return {data, data + cairo_image_surface_get_stride(surface) * cairo_image_surface_get_height(surface)};
}

static void expectSame(const PageRef& page) {
    for (double zoom: {0.7, 1.0, 1.37}) {
        for (int dpiScale: {1, 2}) {
            const auto one = draw(page, zoom, dpiScale, 1);
            const auto many = draw(page, zoom, dpiScale, 7);
            ASSERT_EQ(one.size(), many.size());
            size_t different = 0;
            for (size_t i = 0; i < one.size(); ++i) {
                different += one[i] != many[i];
            }
            EXPECT_EQ(different, 0) << "zoom " << zoom << ", scale " << dpiScale;
        }
    }
}

TEST(StrokeBands, handwritingLooksTheSame) {
    auto doc = LoadHandler().loadDocument(GET_TESTFILE(u8"benchmark/handwritten-text.xopp"));
    ASSERT_TRUE(doc);
    ASSERT_GT(doc->getPage(0)->getSelectedLayer()->getElementsView().size(), 200);
    expectSame(doc->getPage(0));
}

TEST(StrokeBands, orderMattersForOverlappingAndTranslucentStrokes) {
    auto page = std::make_shared<XojPage>(400, 500);
    for (int i = 0; i < 900; ++i) {
        auto s = std::make_unique<Stroke>();
        s->setToolType(i % 3 == 0 ? StrokeTool::HIGHLIGHTER : StrokeTool::PEN);
        s->setColor(Color(static_cast<uint32_t>(i * 7919) & 0xffffffU));
        s->setWidth(1 + i % 9);
        if (i % 5 == 0) {
            s->setFill(100);
        }
        const bool pressure = i % 3 == 1;
        for (int k = 0; k < 12; ++k) {
            const double x = 200 + 190 * std::sin(i * 1.3 + k * 0.4);
            const double y = 250 + 240 * std::cos(i * 0.7 + k * 0.3);
            s->addPoint(pressure ? Point(x, y, 1 + k % 4) : Point(x, y));
        }
        page->getSelectedLayer()->addElement(std::move(s));
    }
    expectSame(page);
}

TEST(StrokeBands, squareEndsReachIntoTheNextBand) {
    auto page = std::make_shared<XojPage>(300, 256);
    for (int i = 0; i < 300; ++i) {
        auto s = std::make_unique<Stroke>();
        s->setStrokeCapStyle(StrokeCapStyle::SQUARE);
        s->setWidth(20);
        s->addPoint(Point(3 + i % 200, 13 + i % 150));
        s->addPoint(Point(43 + i % 200, 53 + i % 150));
        page->getSelectedLayer()->addElement(std::move(s));
    }
    expectSame(page);
}
