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

#include <cstdint>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include <cairo-pdf.h>
#include <gtest/gtest.h>

#ifndef _WIN32
#include <csignal>

#include <sys/resource.h>
#endif

#include "control/ExportHelper.h"
#include "control/xojfile/LoadHandler.h"
#include "control/xojfile/SaveHandler.h"
#include "model/Document.h"
#include "model/DocumentHandler.h"
#include "util/PathUtil.h"

#include "filesystem.h"

class AttachedPdfTest: public ::testing::Test {
protected:
    void SetUp() override {
        folder = Util::getTmpDirSubfolder("attached-pdf-test");
        fs::remove_all(folder);
        fs::create_directories(folder);
    }
    void TearDown() override { fs::remove_all(folder); }

    fs::path makePdf(const std::string& name, int pages) {
        const auto path = folder / name;
        cairo_surface_t* surface = cairo_pdf_surface_create(path.string().c_str(), 300, 200);
        cairo_t* cr = cairo_create(surface);
        for (int i = 0; i < pages; ++i) {
            // Different everywhere, or it would compress to nothing
            for (int64_t k = 1; k < 2000; ++k) {
                cairo_line_to(cr, static_cast<double>((k * k * 7919 + i) % 300),
                              static_cast<double>((k * k * 104729 + i) % 200));
            }
            cairo_stroke(cr);
            cairo_show_page(cr);
        }
        cairo_destroy(cr);
        cairo_surface_destroy(surface);
        return path;
    }
    std::unique_ptr<Document> annotate(const fs::path& pdf) {
        auto doc = std::make_unique<Document>(&handler);
        EXPECT_TRUE(doc->readPdf(pdf, /*initPages=*/true, /*attachToDocument=*/true));
        return doc;
    }
    std::string save(Document& doc, const fs::path& path, bool forRecovery = false) {
        SaveHandler saver(forRecovery);
        saver.prepareSave(&doc, path);
        saver.saveTo(path);
        saver.updateDocumentInfo(&doc);
        return saver.getErrorMessage();
    }
    /// How many pages the note and its PDF have
    static std::pair<size_t, size_t> load(const fs::path& path) {
        LoadHandler loader;
        const auto doc = loader.loadDocument(path);
        return {doc->getPageCount(), doc->getPdfPageCount()};
    }
    static std::string content(const fs::path& path) {
        std::ifstream in(path, std::ios::binary);
        return {std::istreambuf_iterator<char>(in), {}};
    }
    size_t files() const {
        return static_cast<size_t>(std::distance(fs::directory_iterator(folder), fs::directory_iterator()));
    }
    using Pages = std::pair<size_t, size_t>;

    fs::path folder;
    DocumentHandler handler;
};

TEST_F(AttachedPdfTest, ReplacesAnotherNoteWithItsPdf) {
    auto two = annotate(makePdf("two.pdf", 2)), three = annotate(makePdf("three.pdf", 3));
    const auto note = folder / "note.xopp";
    EXPECT_EQ(save(*two, note), "");
    EXPECT_EQ(load(note), Pages(2, 2));
    EXPECT_EQ(save(*three, note), "");
    EXPECT_EQ(load(note), Pages(3, 3));
    EXPECT_EQ(files(), 4);
}

TEST_F(AttachedPdfTest, WritesItOnlyOnce) {
    const auto source = makePdf("two.pdf", 2);
    auto doc = annotate(source);
    const auto note = folder / "note.xopp", pdf = folder / "note.xopp.bg.pdf";
    EXPECT_EQ(save(*doc, note), "");
    // Would be overwritten
    std::ofstream(pdf, std::ios::app) << "% mark";
    const auto before = content(pdf);
    EXPECT_EQ(save(*doc, note), "");
    EXPECT_EQ(content(pdf), before);
    EXPECT_EQ(doc->getPdfFilepath(), source) << "protects it from an export over it";
    // The note that was saved under another name keeps its own
    const auto other = folder / "other.xopp";
    EXPECT_EQ(save(*doc, other), "");
    EXPECT_EQ(load(other), Pages(2, 2));
    EXPECT_EQ(content(pdf), before);
    // Opened again, it already is the file beside the note
    LoadHandler loader;
    const auto opened = loader.loadDocument(note);
    EXPECT_EQ(save(*opened, note), "");
    EXPECT_EQ(content(pdf), before);
}

TEST_F(AttachedPdfTest, ANameWithoutExtensionDoesNotTouchTheOneWith) {
    auto two = annotate(makePdf("two.pdf", 2)), three = annotate(makePdf("three.pdf", 3));
    EXPECT_EQ(save(*two, folder / "note.xopp"), "");
    EXPECT_EQ(save(*three, folder / "note"), "");
    EXPECT_EQ(load(folder / "note.xopp"), Pages(2, 2));
    EXPECT_EQ(load(folder / "note"), Pages(3, 3));
}

#ifndef _WIN32
TEST_F(AttachedPdfTest, FailedSavesLeaveTheOldNoteWithItsPdf) {
    auto two = annotate(makePdf("two.pdf", 2)), three = annotate(makePdf("three.pdf", 3));
    const auto note = folder / "note.xopp", pdf = folder / "note.xopp.bg.pdf";
    ASSERT_EQ(save(*two, note), "");
    const auto noteBefore = content(note), pdfBefore = content(pdf);
    const auto count = files();

    fs::permissions(note, fs::perms::owner_read);
    if (!std::ofstream(note, std::ios::app)) {  // root may write anyway
        EXPECT_NE(save(*three, note), "");
        EXPECT_EQ(content(note), noteBefore);
        EXPECT_EQ(content(pdf), pdfBefore);
        EXPECT_EQ(files(), count);
    }
    fs::permissions(note, fs::perms::owner_read | fs::perms::owner_write);

    // The disk is full before the PDF is complete
    const auto old = std::signal(SIGXFSZ, SIG_IGN);
    rlimit limit{};
    getrlimit(RLIMIT_FSIZE, &limit);
    const rlimit less{static_cast<rlim_t>(fs::file_size(folder / "three.pdf") * 3 / 4), limit.rlim_max};
    setrlimit(RLIMIT_FSIZE, &less);
    const auto error = save(*three, note);
    setrlimit(RLIMIT_FSIZE, &limit);
    std::signal(SIGXFSZ, old);
    EXPECT_NE(error, "");
    EXPECT_EQ(content(note), noteBefore);
    EXPECT_EQ(content(pdf), pdfBefore);
    EXPECT_EQ(files(), count);

    EXPECT_EQ(save(*three, note), "");
    EXPECT_EQ(load(note), Pages(3, 3));
}
#endif

TEST_F(AttachedPdfTest, WritesExactlyTheSamePdf) {
    const auto source = makePdf("two.pdf", 2);
    auto doc = annotate(source);
    ASSERT_EQ(save(*doc, folder / "note.xopp"), "");
    EXPECT_EQ(content(folder / "note.xopp.bg.pdf"), content(source));
}

TEST_F(AttachedPdfTest, AcceptsAPdfWithSomethingInFrontOfIt) {
    const auto odd = folder / "odd.pdf";
    std::ofstream(odd, std::ios::binary) << "some mail header\n" << content(makePdf("two.pdf", 2));
    auto doc = annotate(odd);
    EXPECT_EQ(save(*doc, folder / "note.xopp"), "");
    EXPECT_EQ(load(folder / "note.xopp"), Pages(2, 2));
}

TEST_F(AttachedPdfTest, AnUnusableAttachmentPathLeavesTheOldNote) {
    auto two = annotate(makePdf("two.pdf", 2)), three = annotate(makePdf("three.pdf", 3));
    const auto note = folder / "note.xopp";
    two->setPdfAttributes(folder / "two.pdf", false);  // linked
    ASSERT_EQ(save(*two, note), "");
    fs::create_directory(folder / "note.xopp.bg.pdf");
    EXPECT_NE(save(*three, note), "");
    EXPECT_EQ(load(note), Pages(2, 2));
}

TEST_F(AttachedPdfTest, AMissingPdfStaysMissingUnderAnotherName) {
    auto two = annotate(makePdf("two.pdf", 2)), three = annotate(makePdf("three.pdf", 3));
    const auto note = folder / "note.xopp", other = folder / "other.xopp";
    ASSERT_EQ(save(*two, note), "");
    ASSERT_EQ(save(*three, other), "");
    fs::remove(folder / "note.xopp.bg.pdf");
    LoadHandler loader;
    const auto missing = loader.loadDocument(note);
    EXPECT_EQ(save(*missing, other), "");
    EXPECT_EQ(load(other), Pages(2, 0));
    EXPECT_EQ(content(folder / "other.xopp.bg.pdf.old~"), content(folder / "three.pdf"));
}

TEST_F(AttachedPdfTest, RecoveryRefersToThePdfOnDisk) {
    auto two = annotate(makePdf("two.pdf", 2)), three = annotate(makePdf("three.pdf", 3));
    const auto recovery = folder / "recovery.xopp";
    EXPECT_EQ(save(*two, recovery, true), "");
    EXPECT_EQ(load(recovery), Pages(2, 2));
    EXPECT_EQ(save(*three, recovery, true), "");
    EXPECT_EQ(load(recovery), Pages(3, 3));
    EXPECT_EQ(files(), 3);
}

TEST_F(AttachedPdfTest, RecoveryPrefersTheCopyBesideTheNote) {
    const auto source = makePdf("slides.pdf", 2);
    auto doc = annotate(source);
    ASSERT_EQ(save(*doc, folder / "note.xopp"), "");
    const auto recovery = folder / "recovery.xopp";
    EXPECT_EQ(save(*doc, recovery, true), "");
    makePdf("newer.pdf", 3);
    fs::rename(folder / "newer.pdf", source);
    EXPECT_EQ(load(recovery), Pages(2, 2));
}

TEST_F(AttachedPdfTest, ExportsNeverOverwriteThePdfOfTheNote) {
    const auto source = makePdf("slides.pdf", 2);
    auto doc = annotate(source);
    const auto note = folder / "note.xopp", pdf = folder / "note.xopp.bg.pdf";
    ASSERT_EQ(save(*doc, note), "");
    const auto before = content(pdf);
    for (const auto& forbidden: {source, pdf}) {
        EXPECT_THROW(ExportHelper::exportPdf(doc.get(), forbidden, "1", nullptr, EXPORT_BACKGROUND_ALL, false,
                                             PdfExportBackend::DEFAULT),
                     std::exception);
        EXPECT_EQ(content(forbidden), before);
    }
    // The original is not needed any more
    fs::remove(source);
    ExportHelper::exportPdf(doc.get(), folder / "out.pdf", nullptr, nullptr, EXPORT_BACKGROUND_ALL, false,
                            PdfExportBackend::DEFAULT);
    Document exported(&handler);
    EXPECT_TRUE(exported.readPdf(folder / "out.pdf", true, false));
    EXPECT_EQ(exported.getPdfPageCount(), 2);
}

TEST_F(AttachedPdfTest, ExportsAPdfThatIsInNoFile) {
    Document packaged(&handler);
    ASSERT_TRUE(packaged.readPdf("bg.pdf", true, true, std::make_unique<std::string>(content(makePdf("two.pdf", 2)))));
    ExportHelper::exportPdf(&packaged, folder / "out.pdf", nullptr, nullptr, EXPORT_BACKGROUND_ALL, false,
                            PdfExportBackend::DEFAULT);
    Document exported(&handler);
    EXPECT_TRUE(exported.readPdf(folder / "out.pdf", true, false));
    EXPECT_EQ(exported.getPdfPageCount(), 2);
}

TEST_F(AttachedPdfTest, RecoveryNeverTakesThePdfOfAnotherNote) {
    // From a package, so the PDF is in no file of its own
    const auto two = makePdf("two.pdf", 2);
    Document packaged(&handler);
    ASSERT_TRUE(packaged.readPdf("bg.pdf", true, true, std::make_unique<std::string>(content(two))));
    const auto recovery = folder / "recovery.xopp";
    EXPECT_EQ(save(packaged, recovery, true), "");
    EXPECT_EQ(load(recovery), Pages(2, 2));

    // Its PDF is missing
    auto three = annotate(makePdf("three.pdf", 3));
    ASSERT_EQ(save(*three, folder / "note.xopp"), "");
    fs::remove(folder / "note.xopp.bg.pdf");
    LoadHandler loader;
    const auto missing = loader.loadDocument(folder / "note.xopp");
    ASSERT_EQ(missing->getPdfPageCount(), 0);
    EXPECT_EQ(save(*missing, recovery, true), "");
    EXPECT_EQ(load(recovery), Pages(3, 0));
}
