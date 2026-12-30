/*
 * Xournal++
 *
 * This file is part of the Xournal UnitTests
 *
 * @license GNU GPLv2 or later
 */

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <mutex>
#include <string>

#include <gtest/gtest.h>

#include "control/jobs/ProgressListener.h"
#include "model/Document.h"
#include "model/DocumentHandler.h"
#include "model/Layer.h"
#include "model/Stroke.h"
#include "model/Text.h"
#include "model/XojPage.h"
#include "pdf/base/XojCairoPdfExport.h"
#include "pdf/base/XojPdfDocument.h"
#include "pdf/base/XojPdfPage.h"

#include "filesystem.h"

using xoj::util::Matrix;

namespace {
class Export: public ::testing::Test, protected ProgressListener {
protected:
    void SetUp() override {
        page = std::make_shared<XojPage>(600, 800);
        page->setBackgroundType(PageType(PageTypeFormat::Lined));
        doc.addPage(page);
    }
    void TearDown() override { fs::remove(file); }

    void setMaximumState(size_t) override {}
    void setCurrentState(size_t state) override { exportedPages = state; }

    Text& addText(const char* words, double x, double y) {
        auto text = std::make_unique<Text>();
        text->setText(words);
        text->setTransformation(Matrix::TRANSLATION(x, y));
        auto& ref = *text;
        page->getSelectedLayer()->addElement(std::move(text));
        return ref;
    }
    static auto makeDrawing() -> std::unique_ptr<Stroke> {
        auto stroke = std::make_unique<Stroke>();
        stroke->setWidth(2);
        stroke->addPoint(Point(70, 60));
        stroke->addPoint(Point(300, 160));
        return stroke;
    }

    bool exportPdf(bool layerByLayer = false, const char* layers = nullptr) {
        XojCairoPdfExport pdf(&doc, this);
        static_cast<XojPdfExport&>(pdf).setLayerRange(layers);
        return pdf.createPdf(file, layerByLayer);
    }
    /// Place of the only occurrence of this word on an exported page
    auto find(const char* word, size_t pageNr = 0) const -> XojPdfRectangle {
        XojPdfDocument exported;
        EXPECT_TRUE(exported.load(file, "", nullptr));
        EXPECT_LT(pageNr, exported.getPageCount());
        auto pdfPage = exported.getPage(pageNr);
        auto found = pdfPage ? pdfPage->findText(word) : std::vector<XojPdfRectangle>{};
        EXPECT_EQ(found.size(), 1) << word << " on page " << pageNr;
        return found.empty() ? XojPdfRectangle{} : found.front();
    }

    DocumentHandler handler;
    Document doc{&handler};
    PageRef page;
    fs::path file = fs::temp_directory_path() / "xournalpp-test-units-export.pdf";
    std::atomic<size_t> exportedPages = 0;
};
}  // namespace

TEST_F(Export, OrdinaryTextStaysInPlaceBelowPageAlignedText) {
    addText("aligned", 72, 80).setFollowPage(true);
    addText("ordinary", 280, 500);
    page->refreshTextLayout();
    ASSERT_TRUE(exportPdf());
    const auto place = find("ordinary");
    EXPECT_NEAR(place.x1, 280, 3);
    EXPECT_NEAR(place.y1, 500, 10);
}

TEST_F(Export, TextFlowsOnlyAroundExportedLayers) {
    auto& text = addText("flowing", 72, 80);
    text.setFollowPage(true);
    text.setFlowAroundDrawings(true);
    auto* drawings = new Layer();
    drawings->addElement(makeDrawing());
    page->getLayers().push_back(drawings);
    page->refreshTextLayout();

    ASSERT_TRUE(exportPdf(true));
    EXPECT_NEAR(find("flowing", 0).x1, 72, 3);
    EXPECT_GT(find("flowing", 1).x1, 300);
    ASSERT_TRUE(exportPdf(false, "1"));
    EXPECT_NEAR(find("flowing").x1, 72, 3);

    drawings->setVisible(false);
    ASSERT_TRUE(exportPdf(true));
    EXPECT_GT(find("flowing", 1).x1, 300);
    EXPECT_FALSE(drawings->isVisible());
    ASSERT_TRUE(exportPdf());
    EXPECT_NEAR(find("flowing").x1, 72, 3);
}

TEST_F(Export, LaysTextOutForThePageAsItIsNow) {
    auto& text = addText("flowing", 72, 80);
    text.setFlowAroundDrawings(true);
    page->refreshTextLayout();
    page->getSelectedLayer()->addElement(makeDrawing());
    ASSERT_TRUE(exportPdf());
    EXPECT_GT(find("flowing").x1, 300);
}

TEST_F(Export, WaitsWhileTheDocumentChanges) {
    addText("words", 72, 80).setFollowPage(true);
    std::unique_lock lock(doc);
    auto done = std::async(std::launch::async, [&]() { return exportPdf(); });
    EXPECT_EQ(done.wait_for(std::chrono::milliseconds(500)), std::future_status::timeout);
    EXPECT_EQ(exportedPages, 0);
    lock.unlock();
    EXPECT_TRUE(done.get());
    EXPECT_EQ(exportedPages, 1);
}
