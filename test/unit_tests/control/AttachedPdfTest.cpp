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

#include <chrono>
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

#include "control/CrashHandler.h"
#include "control/ExportHelper.h"
#include "control/xojfile/LoadHandler.h"
#include "control/xojfile/SaveHandler.h"
#include "model/BackgroundImage.h"
#include "model/Document.h"
#include "model/DocumentHandler.h"
#include "model/XojPage.h"
#include "util/PathUtil.h"

#include "config-test.h"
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
        SaveHandler saver(forRecovery ? SaveHandler::AUTOSAVE : SaveHandler::NOTE);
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
    EXPECT_EQ(content(folder / "note.xopp.bg.pdf.old~"), content(folder / "two.pdf")) << "kept, just in case";
    EXPECT_EQ(files(), 5);
}

TEST_F(AttachedPdfTest, WritesItOnlyIfItIsNotThere) {
    const auto source = makePdf("two.pdf", 2);
    auto doc = annotate(source);
    const auto note = folder / "note.xopp", pdf = folder / "note.xopp.bg.pdf";
    EXPECT_EQ(save(*doc, note), "");
    const auto time = fs::last_write_time(pdf) - std::chrono::hours(1);
    fs::last_write_time(pdf, time);
    EXPECT_EQ(save(*doc, note), "");
    EXPECT_EQ(fs::last_write_time(pdf), time);
    // The note under another name has its own
    const auto other = folder / "other.xopp";
    EXPECT_EQ(save(*doc, other), "");
    EXPECT_EQ(load(other), Pages(2, 2));
    EXPECT_EQ(fs::last_write_time(pdf), time);
    LoadHandler loader;
    const auto opened = loader.loadDocument(note);
    EXPECT_EQ(save(*opened, note), "");
    EXPECT_EQ(fs::last_write_time(pdf), time);
}

TEST_F(AttachedPdfTest, KeepsAVersionThatAnotherProgramPutThere) {
    ASSERT_EQ(save(*annotate(makePdf("two.pdf", 2)), folder / "note.xopp"), "");
    const auto note = folder / "note.xopp", other = folder / "note (other version).xopp";
    LoadHandler first, second;
    const auto here = first.loadDocument(note), there = second.loadDocument(note);
    // The other window, or a sync program, saves a page more
    there->addPage(std::make_shared<XojPage>(100, 100));
    EXPECT_EQ(save(*there, note), "");
    EXPECT_FALSE(fs::exists(other));
    EXPECT_EQ(save(*here, note), "");
    EXPECT_EQ(load(note), Pages(2, 2));
    EXPECT_EQ(load(other), Pages(3, 2));
    // Saving again is no conflict
    EXPECT_EQ(save(*here, note), "");
    EXPECT_FALSE(fs::exists(folder / "note (other version 2).xopp"));
}

TEST_F(AttachedPdfTest, RecoveryIsIndependentOfTheNote) {
    auto two = annotate(makePdf("two.pdf", 2));
    const auto note = folder / "note.xopp", recovery = folder / "recovery.xopp";
    ASSERT_EQ(save(*two, note), "");
    two->setFilepath(note);
    EXPECT_EQ(save(*two, recovery, true), "");
    // Some programs write into files instead of replacing them
    const auto three = content(makePdf("three.pdf", 3));
    std::ofstream(folder / "note.xopp.bg.pdf", std::ios::binary | std::ios::in | std::ios::trunc) << three;
    EXPECT_EQ(load(recovery), Pages(2, 2));
    // Written only once
    const auto pdf = folder / "recovery.xopp.bg.pdf";
    const auto time = fs::last_write_time(pdf) - std::chrono::hours(1);
    fs::last_write_time(pdf, time);
    EXPECT_EQ(save(*two, recovery, true), "");
    EXPECT_EQ(fs::last_write_time(pdf), time);
}

TEST_F(AttachedPdfTest, OverlappingSavesKeepBothVersions) {
    ASSERT_EQ(save(*annotate(makePdf("two.pdf", 2)), folder / "note.xopp"), "");
    const auto note = folder / "note.xopp";
    LoadHandler l1, l2;
    const auto first = l1.loadDocument(note), second = l2.loadDocument(note);
    first->addPage(std::make_shared<XojPage>(100, 100));
    second->addPage(std::make_shared<XojPage>(100, 100));
    second->addPage(std::make_shared<XojPage>(100, 100));
    SaveHandler s1, s2;
    s1.prepareSave(first.get(), note);
    s2.prepareSave(second.get(), note);
    s1.write(note);
    s2.write(note);
    s1.commit();
    s2.commit();
    EXPECT_EQ(s1.getErrorMessage() + s2.getErrorMessage(), "");
    EXPECT_EQ(load(note), Pages(4, 2));
    ASSERT_EQ(s2.getKeptFiles().size(), 1);
    EXPECT_EQ(load(s2.getKeptFiles()[0]), Pages(3, 2));

    // Changed again before the window notices
    fs::copy_file(s2.getKeptFiles()[0], note, fs::copy_options::overwrite_existing);
    s2.updateDocumentInfo(second.get());
    SaveHandler s3;
    s3.prepareSave(second.get(), note);
    s3.saveTo(note);
    EXPECT_EQ(s3.getKeptFiles().size(), 1);
}

TEST_F(AttachedPdfTest, RemembersEachFileItWasSavedTo) {
    const auto note = folder / "note.xopp", elsewhere = folder / "elsewhere.xopp";
    ASSERT_EQ(save(*annotate(makePdf("two.pdf", 2)), note), "");
    LoadHandler l1, l2;
    const auto here = l1.loadDocument(note), there = l2.loadDocument(note);
    there->addPage(std::make_shared<XojPage>(100, 100));
    EXPECT_EQ(save(*there, note), "");
    // Save As in between must not forget what we know of the first file
    EXPECT_EQ(save(*here, elsewhere), "");
    EXPECT_EQ(save(*here, note), "");
    EXPECT_EQ(load(folder / "note (other version).xopp"), Pages(3, 2));
}

TEST_F(AttachedPdfTest, AKeptVersionNeverTakesTheFilesOfAnother) {
    const auto note = folder / "note.xopp";
    ASSERT_EQ(save(*annotate(makePdf("two.pdf", 2)), note), "");
    // The user moved an earlier one away, but not its PDF
    const auto left = folder / "note (other version).xopp.bg.pdf";
    fs::copy_file(makePdf("three.pdf", 3), left);
    const auto before = content(left);
    LoadHandler l1, l2;
    const auto here = l1.loadDocument(note), there = l2.loadDocument(note);
    there->addPage(std::make_shared<XojPage>(100, 100));
    EXPECT_EQ(save(*there, note), "");
    EXPECT_EQ(save(*here, note), "");
    EXPECT_EQ(content(left), before);
    EXPECT_EQ(load(folder / "note (other version 2).xopp"), Pages(3, 2));
}

TEST_F(AttachedPdfTest, KeptVersionsAreSafeWhereCaseDoesNotMatter) {
    // As on most USB sticks
    std::ofstream(folder / "case") << "x";
    if (!fs::exists(folder / "CASE")) {
        GTEST_SKIP() << "case matters in " << folder;
    }
    const auto note = folder / "note.xopp";
    ASSERT_EQ(save(*annotate(makePdf("two.pdf", 2)), folder / "Note.xopp"), "");
    ASSERT_EQ(save(*annotate(makePdf("three.pdf", 3)), folder / "Note (other version).xopp"), "");
    fs::rename(folder / "Note.xopp", note);  // but not its PDF
    LoadHandler l1, l2;
    const auto here = l1.loadDocument(note), there = l2.loadDocument(note);
    there->addPage(std::make_shared<XojPage>(100, 100));
    EXPECT_EQ(save(*there, note), "");
    EXPECT_EQ(save(*here, note), "");
    EXPECT_EQ(load(folder / "Note (other version).xopp"), Pages(3, 3));
    EXPECT_EQ(load(folder / "note (other version 2).xopp"), Pages(3, 2));
}

TEST_F(AttachedPdfTest, KnowsWhenAFileOfTheNoteIsGone) {
    const auto note = folder / "note.xopp", pdf = folder / "note.xopp.bg.pdf";
    auto doc = annotate(makePdf("two.pdf", 2));
    EXPECT_EQ(doc->getMissingFile(), fs::path()) << "it was never saved";
    ASSERT_EQ(save(*doc, note), "");
    doc->setFilepath(note);
    doc->rememberFiles();
    EXPECT_EQ(doc->getMissingFile(), fs::path());
    LoadHandler loader, package;
    const auto opened = loader.loadDocument(note);
    fs::remove(pdf);
    EXPECT_EQ(doc->getMissingFile(), pdf);
    EXPECT_EQ(opened->getMissingFile(), pdf);
    EXPECT_EQ(save(*opened, note), "");
    EXPECT_EQ(opened->getMissingFile(), fs::path());
    EXPECT_EQ(load(note), Pages(2, 2));
    fs::remove(note);
    EXPECT_EQ(opened->getMissingFile(), note);
    EXPECT_EQ(package.loadDocument(GET_TESTFILE(u8"packaged_xopp/pdfBackground/new.xopp"))->getMissingFile(), fs::path());
}

TEST_F(AttachedPdfTest, NotesThatBecameLinksToARecoveryStayWhole) {
    const auto note = folder / "note.xopp", recovery = folder / ".note.1.autosave.xopp";
    auto doc = annotate(makePdf("two.pdf", 2));
    ASSERT_EQ(save(*doc, note), "");
    ASSERT_EQ(save(*doc, recovery, /*forRecovery=*/true), "");
    std::error_code failed;
    for (const char* end: {"", ".bg.pdf"}) {
        fs::remove(note.string() + end);
        fs::create_symlink(recovery.string() + end, note.string() + end, failed);
    }
    if (failed) {
        GTEST_SKIP() << "no links in " << folder;
    }
    // The next recovery file is not for the note
    doc->addPage(std::make_shared<XojPage>(100, 100));
    ASSERT_EQ(save(*doc, recovery, /*forRecovery=*/true), "");
    EXPECT_EQ(load(note), Pages(2, 2));
    EXPECT_EQ(load(recovery), Pages(3, 2));
    // And saving the note does not go there
    fs::remove(note);
    fs::create_symlink(recovery, note);
    doc->addPage(std::make_shared<XojPage>(100, 100));
    ASSERT_EQ(save(*doc, note), "");
    EXPECT_FALSE(fs::is_symlink(note));
    fs::remove(recovery);
    fs::remove(recovery.string() + ".bg.pdf");
    EXPECT_EQ(load(note), Pages(4, 2));
}

TEST_F(AttachedPdfTest, ANoteThatBecameALinkToItsCopyLeavesTheCopyAlone) {
    const auto note = folder / "note.xopp", copy = folder / "copy.xopp";
    ASSERT_EQ(save(*annotate(makePdf("two.pdf", 2)), note), "");
    fs::copy_file(note, copy);
    fs::copy_file(note.string() + ".bg.pdf", copy.string() + ".bg.pdf");
    LoadHandler loader;
    const auto opened = loader.loadDocument(note);
    std::error_code failed;
    for (const char* end: {"", ".bg.pdf"}) {
        fs::remove(note.string() + end);
        fs::create_symlink(copy.string() + end, note.string() + end, failed);
    }
    if (failed) {
        GTEST_SKIP() << "no links in " << folder;
    }
    opened->addPage(std::make_shared<XojPage>(100, 100));
    EXPECT_EQ(save(*opened, note), "");
    EXPECT_EQ(load(note), Pages(3, 2));
    EXPECT_EQ(load(copy), Pages(2, 2));
}

TEST_F(AttachedPdfTest, ANoteOpenedThroughALinkToARecoveryGetsItsOwnFile) {
    const auto recovery = folder / ".note.1.autosave.xopp", copy = folder / "copy.xopp";
    ASSERT_EQ(save(*annotate(makePdf("two.pdf", 2)), recovery, /*forRecovery=*/true), "");
    std::error_code failed;
    fs::create_symlink(recovery, copy, failed);
    if (failed) {
        GTEST_SKIP() << "no links in " << folder;
    }
    LoadHandler loader;
    const auto opened = loader.loadDocument(copy);
    opened->addPage(std::make_shared<XojPage>(100, 100));
    EXPECT_EQ(save(*opened, copy), "");
    fs::remove(recovery);
    fs::remove(recovery.string() + ".bg.pdf");
    EXPECT_EQ(load(copy), Pages(3, 2));
}

TEST_F(AttachedPdfTest, RecoveryReplacesALinkAndNotTheNote) {
    const auto note = folder / "note.xopp", recovery = folder / ".note.autosave.xopp";
    auto doc = annotate(makePdf("two.pdf", 2));
    ASSERT_EQ(save(*doc, note), "");
    // A program that saves space found them to be the same
    std::error_code failed;
    fs::create_symlink(note, recovery, failed);
    if (failed) {
        GTEST_SKIP() << "no links in " << folder;
    }
    const auto before = content(note);
    doc->addPage(std::make_shared<XojPage>(100, 100));
    SaveHandler saver(SaveHandler::AUTOSAVE);
    saver.prepareSave(doc.get(), recovery);
    saver.saveTo(recovery);
    EXPECT_EQ(saver.getErrorMessage(), "");
    EXPECT_EQ(content(note), before);
    EXPECT_FALSE(fs::is_symlink(recovery));
    EXPECT_EQ(load(recovery), Pages(3, 2));
    EXPECT_EQ(saver.getAttachments(), std::vector<fs::path>{fs::path(recovery) += ".bg.pdf"});
}

TEST_F(AttachedPdfTest, APictureThatDisappearsWhileSavingIsNoticed) {
    Document doc(&handler);
    auto page = std::make_shared<XojPage>(100, 100);
    BackgroundImage image;
    image.loadFile(GET_TESTFILE(u8"images/r90.jpg"), nullptr);
    ASSERT_FALSE(image.isEmpty());
    image.setAttach(true);
    page->setBackgroundImage(image);
    page->setBackgroundType(PageType(PageTypeFormat::Image));
    doc.addPage(page);
    const auto note = folder / "note.xopp", picture = folder / "note.xopp.bg_1.png";
    ASSERT_EQ(save(doc, note), "");
    ASSERT_TRUE(fs::exists(picture));
    SaveHandler saver;
    saver.prepareSave(&doc, note);
    saver.write(note);
    fs::remove(picture);
    saver.commit();
    EXPECT_NE(saver.getErrorMessage(), "");
    EXPECT_EQ(save(doc, note), "");
    EXPECT_TRUE(fs::exists(picture));
}

TEST_F(AttachedPdfTest, APdfThatDisappearsWhileSavingIsNoticed) {
    auto two = annotate(makePdf("two.pdf", 2));
    const auto note = folder / "note.xopp";
    ASSERT_EQ(save(*two, note), "");
    SaveHandler saver;
    saver.prepareSave(two.get(), note);
    fs::remove(folder / "note.xopp.bg.pdf");
    saver.saveTo(note);
    EXPECT_NE(saver.getErrorMessage(), "");
    EXPECT_EQ(save(*two, note), "");
    EXPECT_EQ(load(note), Pages(2, 2));
}

TEST_F(AttachedPdfTest, StaysWithThePdfThatWasOpened) {
    const auto source = makePdf("two.pdf", 2);
    auto doc = annotate(source);
    const auto note = folder / "note.xopp", pdf = folder / "note.xopp.bg.pdf";
    ASSERT_EQ(save(*doc, note), "");
    const auto own = content(pdf);
    // Somebody replaces both files
    const auto three = content(makePdf("three.pdf", 3));
    std::ofstream(source, std::ios::binary) << three;
    std::ofstream(pdf, std::ios::binary) << three;
    EXPECT_EQ(save(*doc, note), "");
    EXPECT_EQ(load(note), Pages(2, 2));
    EXPECT_EQ(content(pdf), own);
    EXPECT_EQ(content(folder / "note.xopp.bg.pdf.old~"), three) << "not lost either";
}

#ifndef _WIN32
TEST_F(AttachedPdfTest, LinksToNotesKeepNoteAndPdfTogether) {
    auto two = annotate(makePdf("two.pdf", 2)), three = annotate(makePdf("three.pdf", 3));
    fs::create_directories(folder / "real");
    const auto real = folder / "real" / "note.xopp", link = folder / "link.xopp";
    ASSERT_EQ(save(*two, real), "");
    fs::create_symlink(fs::path("real") / "note.xopp", link);
    EXPECT_EQ(load(link), Pages(2, 2));
    EXPECT_EQ(save(*three, link), "");
    EXPECT_TRUE(fs::is_symlink(link));
    EXPECT_EQ(load(link), Pages(3, 3));
    EXPECT_EQ(load(real), Pages(3, 3));

    // A link where the PDF belongs leads to a PDF of somebody else
    const auto foreign = makePdf("foreign.pdf", 1), other = folder / "other.xopp";
    const auto before = content(foreign);
    fs::create_symlink(foreign, folder / "other.xopp.bg.pdf");
    EXPECT_EQ(save(*two, other), "");
    EXPECT_EQ(load(other), Pages(2, 2));
    EXPECT_EQ(content(foreign), before);
}
#endif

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

TEST_F(AttachedPdfTest, RecoveryHasTheRightPdfAndKeepsItAttached) {
    auto two = annotate(makePdf("two.pdf", 2)), three = annotate(makePdf("three.pdf", 3));
    const auto recovery = folder / "recovery.xopp";
    EXPECT_EQ(save(*two, recovery, true), "");
    EXPECT_EQ(load(recovery), Pages(2, 2));
    EXPECT_EQ(save(*three, recovery, true), "");
    EXPECT_EQ(load(recovery), Pages(3, 3));
    EXPECT_EQ(files(), 4);
    LoadHandler loader;
    EXPECT_TRUE(loader.loadDocument(recovery)->isAttachPdf());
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
    doc->setFilepath(note);
    fs::create_hard_link(pdf, folder / "same.pdf");
    for (const auto& forbidden: {source, pdf, folder / "same.pdf", note}) {
        const auto before = content(forbidden);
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

TEST_F(AttachedPdfTest, ExportWithoutThePdfFailsAndKeepsTheOldExport) {
    auto two = annotate(makePdf("two.pdf", 2));
    const auto note = folder / "note.xopp", out = folder / "out.pdf";
    ASSERT_EQ(save(*two, note), "");
    fs::remove(folder / "note.xopp.bg.pdf");
    std::ofstream(out) << "exported before";
    LoadHandler loader;
    const auto missing = loader.loadDocument(note);
    EXPECT_THROW(ExportHelper::exportPdf(missing.get(), out, nullptr, nullptr, EXPORT_BACKGROUND_ALL, false,
                                         PdfExportBackend::DEFAULT),
                 std::exception);
    EXPECT_EQ(content(out), "exported before");
    ExportHelper::exportPdf(missing.get(), out, nullptr, nullptr, EXPORT_BACKGROUND_NONE, false,
                            PdfExportBackend::DEFAULT);
    EXPECT_NE(content(out), "exported before");
}

#ifndef _WIN32
/// Files cannot get larger than this while it lives
class FullDisk {
public:
    explicit FullDisk(rlim_t size): old(std::signal(SIGXFSZ, SIG_IGN)) {
        getrlimit(RLIMIT_FSIZE, &limit);
        const rlimit less{size, limit.rlim_max};
        setrlimit(RLIMIT_FSIZE, &less);
    }
    ~FullDisk() {
        setrlimit(RLIMIT_FSIZE, &limit);
        std::signal(SIGXFSZ, old);
    }

private:
    rlimit limit{};
    void (*old)(int);
};

TEST_F(AttachedPdfTest, ExportsAreCompleteOrNotThere) {
    auto two = annotate(makePdf("two.pdf", 2));
    const auto pdf = folder / "out.pdf", png = folder / "out.png";
    const auto exportPdf = [&](PdfExportBackend backend) {
        ExportHelper::exportPdf(two.get(), pdf, nullptr, nullptr, EXPORT_BACKGROUND_ALL, false, backend);
    };
    const auto exportPng = [&]() {
        ExportHelper::exportImg(two.get(), png, "1", nullptr, 72, -1, -1, EXPORT_BACKGROUND_ALL);
    };
    exportPdf(PdfExportBackend::DEFAULT);
    exportPng();
    const auto pdfBefore = content(pdf), pngBefore = content(png);
    const auto count = files();
    {
        FullDisk disk(1000);
        EXPECT_THROW(exportPdf(PdfExportBackend::DEFAULT), std::exception);
        EXPECT_THROW(exportPdf(PdfExportBackend::CAIRO), std::exception);
        EXPECT_THROW(exportPng(), std::exception);
    }
    EXPECT_EQ(content(pdf), pdfBefore);
    EXPECT_EQ(content(png), pngBefore);
    EXPECT_EQ(files(), count);
    // Of several pictures, the second would replace the background of a page
    fs::rename(makePdf("other.pdf", 1), folder / "page-2.png");
    BackgroundImage image;
    image.loadFile(png, nullptr);
    image.setFilepath(folder / "page-2.png");
    two->getPage(0)->setBackgroundImage(image);
    const auto picture = content(folder / "page-2.png");
    EXPECT_THROW(ExportHelper::exportImg(two.get(), folder / "page.png", nullptr, nullptr, 72, -1, -1,
                                         EXPORT_BACKGROUND_ALL),
                 std::exception);
    EXPECT_EQ(content(folder / "page-2.png"), picture);
    EXPECT_FALSE(fs::exists(folder / "page-1.png"));
    // Pictures do not overwrite the PDF of the note either
    EXPECT_THROW(ExportHelper::exportImg(two.get(), folder / "two.pdf", "1", nullptr, 72, -1, -1,
                                         EXPORT_BACKGROUND_ALL),
                 std::exception);
}

TEST_F(AttachedPdfTest, RecoveryOnAFullDiskNeverGetsAnotherPdf) {
    const auto source = makePdf("slides.pdf", 2);
    auto doc = annotate(source);
    const auto note = folder / "note.xopp", recovery = folder / "recovery.xopp";
    ASSERT_EQ(save(*doc, note), "");
    doc->setFilepath(note);
    fs::rename(makePdf("newer.pdf", 3), source);
    const auto emergency = [&](Document& d) {
        SaveHandler saver(SaveHandler::EMERGENCY);
        saver.prepareSave(&d, recovery);
        saver.saveTo(recovery);
        return saver.getErrorMessage();
    };
    {
        FullDisk disk(1500);
        EXPECT_EQ(emergency(*doc), "");
    }
    EXPECT_EQ(load(recovery), Pages(2, 2));

    // Never saved, so there is no other copy. The notes are saved without
    doc->setFilepath({});
    fs::remove(folder / "recovery.xopp.bg.pdf");
    std::ofstream(folder / "recovery.xopp.bg.pdf") << "of an older crash";
    const auto before = content(recovery);
    {
        FullDisk disk(1500);
        EXPECT_NE(save(*doc, recovery, true), "") << "an autosave keeps the one before";
        EXPECT_EQ(content(recovery), before);
        EXPECT_EQ(emergency(*doc), "");
    }
    EXPECT_EQ(load(recovery), Pages(2, 0));
}

TEST_F(AttachedPdfTest, LinkedFoldersLeadToTheRightPdf) {
    fs::create_directories(folder / "actual" / "notes");
    fs::create_directory_symlink(folder / "actual" / "notes", folder / "alias");
    auto doc = std::make_unique<Document>(&handler);
    ASSERT_TRUE(doc->readPdf(makePdf("two.pdf", 2), true, false));
    fs::rename(makePdf("wrong.pdf", 3), folder / "actual" / "two.pdf");
    EXPECT_EQ(save(*doc, folder / "alias" / "note.xopp"), "");
    EXPECT_EQ(load(folder / "alias" / "note.xopp"), Pages(2, 2));
    EXPECT_EQ(load(folder / "actual" / "notes" / "note.xopp"), Pages(2, 2));
    // Opened through the link and saved again
    fs::rename(makePdf("wrong.pdf", 3), folder.parent_path() / "two.pdf");
    for (int i = 0; i < 2; ++i) {
        LoadHandler loader;
        const auto opened = loader.loadDocument(folder / "alias" / "note.xopp");
        EXPECT_EQ(save(*opened, folder / "alias" / "note.xopp"), "");
        EXPECT_EQ(load(folder / "alias" / "note.xopp"), Pages(2, 2));
    }
    fs::remove(folder.parent_path() / "two.pdf");
}

TEST_F(AttachedPdfTest, AFolderThatIsClosedIsAnError) {
    auto two = annotate(makePdf("two.pdf", 2));
    fs::create_directories(folder / "closed");
    const auto note = folder / "closed" / "note.xopp";
    ASSERT_EQ(save(*two, note), "");
    fs::permissions(folder / "closed", fs::perms::none);
    if (!std::ifstream(note)) {  // root may do anything
        EXPECT_NE(save(*two, note), "");
        EXPECT_NE(save(*two, note, true), "");
    }
    fs::permissions(folder / "closed", fs::perms::owner_all);
    EXPECT_EQ(load(note), Pages(2, 2));
}
#endif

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

TEST_F(AttachedPdfTest, ADamagedRecoveryIsKeptWithItsPdf) {
    const auto file = folder / "emergencysave-12.xopp", other = folder / "emergencysave-123.xopp";
    ASSERT_EQ(save(*annotate(makePdf("two.pdf", 2)), file, /*forRecovery=*/true), "");
    ASSERT_EQ(save(*annotate(makePdf("three.pdf", 3)), other, /*forRecovery=*/true), "");
    const auto kept = keepDamagedRecovery(file);
    EXPECT_FALSE(fs::exists(file));
    EXPECT_FALSE(fs::exists(file.string() + ".bg.pdf"));
    EXPECT_TRUE(kept.parent_path().filename().string().starts_with("Damaged recovery file ")) << kept;
    EXPECT_EQ(load(kept), Pages(2, 2));
    // Another one at the same time, with the same name
    ASSERT_EQ(save(*annotate(folder / "three.pdf"), file, /*forRecovery=*/true), "");
    EXPECT_EQ(load(keepDamagedRecovery(file)), Pages(3, 3));
    EXPECT_EQ(load(kept), Pages(2, 2));
    EXPECT_EQ(load(other), Pages(3, 3));
}
