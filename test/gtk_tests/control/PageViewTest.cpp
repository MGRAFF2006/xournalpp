#include <fstream>
#include <functional>

#include <config-test.h>

#include "../dialog/GtkTest.h"
#include "control/Control.h"
#include "control/actions/ActionDatabase.h"
#include "control/ToolHandler.h"
#include "control/jobs/AutosaveJob.h"
#include "control/layer/LayerController.h"
#include "control/tools/TextEditor.h"
#include "control/xojfile/LoadHandler.h"
#include "gui/GladeSearchpath.h"
#include "gui/MainWindow.h"
#include "gui/PageView.h"
#include "gui/XournalView.h"
#include "gui/inputdevices/PositionInputData.h"
#include "model/Document.h"
#include "model/DocumentChangeType.h"
#include "model/Layer.h"
#include "model/Stroke.h"
#include "model/Text.h"
#include "model/XojPage.h"
#include "undo/InsertUndoAction.h"
#include "undo/UndoRedoHandler.h"
#include "util/PathUtil.h"

class PageViewTest: public GtkTest {
protected:
    virtual void check() = 0;

    void runTest(GtkApplication* app) override {
        GladeSearchpath paths;
        paths.addSearchDirectory(GET_UI_FOLDER);
        paths.addSearchDirectory(GET_GENERATED_RESOURCES);
        Control ctrl(G_APPLICATION(app), &paths);
        MainWindow window(&paths, &ctrl, app);
        ctrl.initWindow(&window, true);
        ctrl.enableAutosave(false);
        window.populate(&paths);
        control = &ctrl;
        page = std::make_shared<XojPage>(600, 800);
        layer = page->getSelectedLayer();
        ctrl.getDocument()->addPage(page);
        ctrl.fireDocumentChanged(DOCUMENT_CHANGE_COMPLETE);
        window.show(nullptr);
        settle();
        ctrl.getLayerController()->pageSelected(0);
        view = window.getXournal()->getViewFor(0);
        ASSERT_NE(view, nullptr);
        check();
    }

    static void settle() {
        for (int i = 0; i < 600; ++i) {
            g_main_context_iteration(nullptr, false);
            g_usleep(500);
        }
    }

    auto at(double x, double y) const -> PositionInputData {
        const double zoom = window()->getZoom();
        PositionInputData pos{};
        pos.x = x * zoom;
        pos.y = y * zoom;
        pos.deviceId = DeviceId(gdk_seat_get_pointer(gdk_display_get_default_seat(gdk_display_get_default())));
        return pos;
    }
    auto window() const -> XournalView* { return control->getWindow()->getXournal(); }

    static auto addDrawing(Layer* to, double x, double y) -> const Element* {
        auto stroke = std::make_unique<Stroke>();
        stroke->setWidth(2);
        stroke->addPoint(Point(x, y));
        stroke->addPoint(Point(x + 230, y + 60));
        const auto* res = stroke.get();
        to->addElement(std::move(stroke));
        return res;
    }
    auto addText(const char* words, double x, double y) const -> Text* {
        auto text = std::make_unique<Text>();
        text->setText(words);
        text->setTransformation(xoj::util::Matrix::TRANSLATION(x, y));
        auto* res = text.get();
        layer->addElement(std::move(text));
        return res;
    }

    Control* control = nullptr;
    XojPageView* view = nullptr;
    PageRef page;
    Layer* layer = nullptr;
};

class VerticalSpace: public PageViewTest {
    void check() override {
        // Lifted elements lie between others in the layer
        addDrawing(layer, 100, 300);
        addDrawing(layer, 100, 20);
        const auto* moved = addText("words", 100, 400);
        addDrawing(layer, 100, 40);
        const auto order = layer->getElementsView().clone();
        const double y = moved->getOrigin().y;
        auto* undo = control->getUndoRedoHandler();

        control->selectTool(TOOL_VERTICAL_SPACE);
        const auto start = at(200, 200);
        view->onButtonPressEvent(start);
        view->onMotionNotifyEvent(at(200, 260));
        EXPECT_EQ(layer->getElementsView().size(), 2);
        view->onSequenceCancelEvent(start.deviceId);
        view->onButtonReleaseEvent(at(200, 260));
        EXPECT_EQ(layer->getElementsView().clone(), order);
        EXPECT_EQ(moved->getOrigin().y, y);
        EXPECT_FALSE(undo->canUndo());

        // What comes before saving, closing and undoing, while the pen is still down
        view->onButtonPressEvent(start);
        view->onMotionNotifyEvent(at(200, 260));
        control->clearSelectionEndText();
        EXPECT_EQ(layer->getElementsView().size(), order.size());
        EXPECT_GT(moved->getOrigin().y, y + 40);
        EXPECT_TRUE(undo->canUndo());
        view->onButtonReleaseEvent(at(200, 260));
        EXPECT_EQ(layer->getElementsView().size(), order.size());
    }
};
TEST_F(VerticalSpace, NothingGetsLost) {}

class HiddenLayer: public PageViewTest {
    void check() override {
        addDrawing(layer, 60, 180);
        addText("words", 100, 500);
        page->getLayers().push_back(new Layer());
        page->setSelectedLayerId(2);
        settle();
        control->selectTool(TOOL_TEXT);
        control->getToolHandler()->getTool(TOOL_TEXT).setTextFlowDrawings(true);
        view->onButtonPressEvent(at(100, 200));
        view->onButtonReleaseEvent(at(100, 200));
        auto* editor = window()->getTextEditor();
        ASSERT_NE(editor, nullptr);
        EXPECT_GT(editor->getTextLayout().indexToPos(0).x, 100 * PANGO_SCALE);

        size_t count = 0;
        XojPdfRectangle match;
        EXPECT_TRUE(view->searchTextOnPage("words", 1, &count, &match));
        EXPECT_EQ(count, 1);

        control->getLayerController()->setLayerVisible(1, false);
        settle();
        EXPECT_LT(editor->getTextLayout().indexToPos(0).x, 100 * PANGO_SCALE);
        EXPECT_FALSE(view->searchTextOnPage("words", 1, &count, &match));
        EXPECT_EQ(count, 0);
    }
};
TEST_F(HiddenLayer, LeavesTheEditorAndTheSearch) {}

class PrintDialog: public PageViewTest {
    void check() override {
        auto* text = addText("words that follow the page", 10, 90);
        text->setFollowPage(true);
        page->firePageChanged();
        settle();
        page->setBackgroundType(PageType(PageTypeFormat::Plain));
        page->firePageChanged();  // Queues the new layout, which now runs inside the dialog
        const double before = text->getBoundingBox().x;
        struct State {
            Text* text;
            double shown = 0;
            bool found = false;
        } state{text};
        const guint closer = g_timeout_add(
                500,
                +[](gpointer data) -> gboolean {
                    auto& state = *static_cast<State*>(data);
                    auto* windows = gtk_window_list_toplevels();
                    for (auto* l = windows; l; l = l->next) {
                        if (GTK_IS_DIALOG(l->data) && gtk_widget_get_visible(GTK_WIDGET(l->data))) {
                            state.found = true;
                            state.shown = state.text->getBoundingBox().x;
                            gtk_dialog_response(GTK_DIALOG(l->data), GTK_RESPONSE_CANCEL);
                        }
                    }
                    g_list_free(windows);
                    return G_SOURCE_CONTINUE;
                },
                &state);
        control->print();
        g_source_remove(closer);
        EXPECT_TRUE(state.found);
        EXPECT_LT(state.shown, before);
    }
};
TEST_F(PrintDialog, LeavesTheDocumentUsable) {}

class AutosaveWithTakenElements: public PageViewTest {
    void check() override {
        const auto folder = Util::getTmpDirSubfolder("autosave-test");
        const auto file = AutosaveJob::fileFor(folder / "note.xopp", control->getUndoRedoHandler()->getDocumentId());
        fs::remove(file);
        control->getDocument()->setFilepath(folder / "note.xopp");
        auto* undo = control->getUndoRedoHandler();
        undo->addUndoAction(std::make_unique<InsertUndoAction>(page, layer, addDrawing(layer, 100, 300)));
        ASSERT_TRUE(undo->isChangedAutosave());

        // The tool takes the drawing after the job was queued
        auto* job = new AutosaveJob(control);
        control->selectTool(TOOL_VERTICAL_SPACE);
        view->onButtonPressEvent(at(300, 200));
        ASSERT_EQ(layer->getElementsView().size(), 0);
        job->execute();
        settle();
        EXPECT_FALSE(fs::exists(file));
        view->onSequenceCancelEvent(at(0, 0).deviceId);
        EXPECT_EQ(layer->getElementsView().size(), 1);
        job->unref();
        EXPECT_TRUE(undo->isChangedAutosave()) << "it has to be tried again";

        job = new AutosaveJob(control);
        job->execute();
        settle();
        job->unref();
        EXPECT_TRUE(fs::exists(file));
        EXPECT_FALSE(undo->isChangedAutosave());
        fs::remove(file);
    }
};
TEST_F(AutosaveWithTakenElements, KeepsTheOldFile) {}

class AutosaveMeetsChanges: public PageViewTest {
    void check() override {
        const auto folder = Util::getTmpDirSubfolder("autosave-test");
        const auto file = AutosaveJob::fileFor(folder / "changing.xopp", control->getUndoRedoHandler()->getDocumentId());
        fs::remove(file);
        control->getDocument()->setFilepath(folder / "changing.xopp");
        auto* undo = control->getUndoRedoHandler();
        undo->addUndoAction(std::make_unique<InsertUndoAction>(page, layer, addDrawing(layer, 100, 300)));

        // The file is written without the drawing, which then comes back
        auto* job = new AutosaveJob(control);
        undo->undo();
        job->execute();
        settle();
        job->unref();
        undo->redo();
        EXPECT_TRUE(undo->isChangedAutosave()) << "the drawing is in no file";

        // The same after the drawing was in a file, which the one without it replaces
        job = new AutosaveJob(control);
        job->execute();
        settle();
        job->unref();
        ASSERT_FALSE(undo->isChangedAutosave());
        undo->undo();
        job = new AutosaveJob(control);
        job->execute();
        undo->redo();
        settle();
        job->unref();
        EXPECT_TRUE(undo->isChangedAutosave()) << "the drawing is in no file any more";

        // Closed before the job is done
        fs::remove(file);
        job = new AutosaveJob(control);
        job->execute();
        control->close([](bool) {}, true, false, true);
        settle();
        job->unref();
        EXPECT_FALSE(fs::exists(file));
        EXPECT_FALSE(fs::exists(file.string() + "~"));
        EXPECT_FALSE(undo->isChangedAutosave());
    }
};
TEST_F(AutosaveMeetsChanges, NeverTakesThemForSaved) {}

class AutosaveWithAttachments: public PageViewTest {
    void autosave() {
        auto* job = new AutosaveJob(control);
        job->execute();
        settle();
        job->unref();
    }
    void check() override {
        const auto folder = Util::getTmpDirSubfolder("autosave-attachments");
        fs::remove_all(folder);
        fs::create_directories(folder);
        const auto file = AutosaveJob::fileFor(folder / "note.xopp", control->getUndoRedoHandler()->getDocumentId());
        // Files of others that look alike, such as the one that Xournal++ 1.3.8 leaves when it is interrupted
        const std::vector<fs::path> others = {file.string() + ".swap", file.string() + ".recovered.xopp",
                                              file.string() + "~.other", file.string() + ".other"};
        for (const auto& other: others) {
            std::ofstream(other) << other.string();
        }
        const auto count = [&]() { return std::distance(fs::directory_iterator(folder), {}); };

        BackgroundImage picture;
        picture.loadFile(fs::path(GET_TESTFILE(u8"images/r90.jpg")), nullptr);
        ASSERT_FALSE(picture.isEmpty());
        picture.setAttach(true);
        page->setBackgroundImage(picture);
        page->setBackgroundType(PageType(PageTypeFormat::Image));
        auto* doc = control->getDocument();
        doc->setFilepath(folder / "note.xopp");
        autosave();
        ASSERT_TRUE(fs::exists(file));
        EXPECT_EQ(count(), 4 + 2);
        {
            LoadHandler loader;
            EXPECT_NE(loader.loadDocument(file)->getPage(0)->getBackgroundImage().getPixbuf(), nullptr);
        }

        // Now a PDF from a package instead of the picture, which is in no file of its own
        const auto open = [&](const fs::path& path, const char* name) {
            LoadHandler source;
            doc->lock();
            *doc = *source.loadDocument(path);
            doc->setFilepath(folder / name);
            doc->unlock();
            ASSERT_TRUE(doc->isAttachPdf());
        };
        const auto expectSamePdf = [&](const fs::path& path) {
            LoadHandler loader;
            const auto loaded = loader.loadDocument(path);
            EXPECT_FALSE(loader.isAttachedPdfMissing());
            ASSERT_GT(doc->getPdfPageCount(), 0);
            ASSERT_EQ(loaded->getPdfPageCount(), doc->getPdfPageCount());
            EXPECT_EQ(loaded->getPdfPage(0)->getWidth(), doc->getPdfPage(0)->getWidth());
        };
        open(GET_TESTFILE(u8"packaged_xopp/pdfBackground/new.xopp"), "note.xopp");
        for (int i = 0; i < 2; ++i) {
            autosave();
            EXPECT_EQ(count(), 4 + 2);
            expectSamePdf(file);
        }

        // The next note has another file for it, but it is the same PDF
        open(GET_TESTFILE(u8"packaged_xopp/pdfBackground/old.xopp"), "note.xopp");
        autosave();
        EXPECT_EQ(count(), 4 + 2);
        expectSamePdf(file);

        control->deleteLastAutosaveFile();
        EXPECT_EQ(count(), 4);
        for (const auto& other: others) {
            std::string content;
            std::getline(std::ifstream(other), content);
            EXPECT_EQ(content, other.string());
        }
        fs::remove_all(folder);
    }
};
TEST_F(AutosaveWithAttachments, KeepsThemTogetherAndOthersAlone) {}

class AutosaveOfAReopenedNote: public PageViewTest {
    void check() override {
        const auto folder = Util::getTmpDirSubfolder("autosave-reopened");
        fs::remove_all(folder);
        fs::create_directories(folder);
        const auto note = folder / "note.xopp";
        for (const char8_t* name: {u8"", u8".bg.pdf"}) {
            fs::copy_file(fs::path(GET_TESTFILE(u8"packaged_xopp/pdfBackground/old.xopp")) += name, fs::path(note) += name);
        }
        const auto open = [&]() {
            control->openFileWithoutSavingTheCurrentDocument(note, false, -1, [](bool) {});
            settle();
        };
        open();
        auto* job = new AutosaveJob(control);
        job->execute();
        settle();
        job->unref();
        const auto complete = AutosaveJob::fileFor(note, control->getUndoRedoHandler()->getDocumentId());
        ASSERT_TRUE(fs::exists(complete.string() + ".bg.pdf"));
        fs::remove(note.string() + ".bg.pdf");
        open();
        EXPECT_NE(complete, AutosaveJob::fileFor(note, control->getUndoRedoHandler()->getDocumentId()));
        control->deleteLastAutosaveFile();  // As when quitting, without any change
        EXPECT_TRUE(fs::exists(complete));
        EXPECT_TRUE(fs::exists(complete.string() + ".bg.pdf")) << "this can be the last copy";

        // The same if it disappears while another one is chosen
        fs::copy_file(complete.string() + ".bg.pdf", note.string() + ".bg.pdf");
        open();
        job = new AutosaveJob(control);
        job->execute();
        settle();
        job->unref();
        const auto last = AutosaveJob::fileFor(note, control->getUndoRedoHandler()->getDocumentId());
        ASSERT_TRUE(fs::exists(last.string() + ".bg.pdf"));
        fs::remove(note.string() + ".bg.pdf");
        control->openFileWithoutSavingTheCurrentDocument(GET_TESTFILE(u8"packaged_xopp/pdfBackground/new.xopp"), false, -1,
                                                         [](bool) {});
        settle();
        control->deleteLastAutosaveFile();
        EXPECT_TRUE(fs::exists(last.string() + ".bg.pdf"));
        fs::remove_all(folder);
    }
};
TEST_F(AutosaveOfAReopenedNote, KeepsTheLastCopyOfItsPdf) {}

class AutosaveWhileTyping: public PageViewTest {
    static std::vector<std::string> textsIn(const fs::path& file) {
        LoadHandler loader;
        const auto doc = loader.loadDocument(file);
        std::vector<std::string> res;
        for (const auto& e: doc->getPage(0)->getSelectedLayer()->getElementsView()) {
            if (const auto* text = dynamic_cast<const Text*>(e)) {
                res.push_back(text->getText());
            }
        }
        return res;
    }
    void check() override {
        const auto folder = Util::getTmpDirSubfolder("autosave-typing");
        fs::remove_all(folder);
        fs::create_directories(folder);
        const auto file = AutosaveJob::fileFor(folder / "note.xopp", control->getUndoRedoHandler()->getDocumentId());
        control->getDocument()->setFilepath(folder / "note.xopp");
        const auto autosave = [&]() {
            auto* job = new AutosaveJob(control);
            job->execute();
            settle();
            job->unref();
        };
        autosave();
        EXPECT_TRUE(control->isTypingAutosaved());

        control->selectTool(TOOL_TEXT);
        view->onButtonPressEvent(at(100, 200));
        view->onButtonReleaseEvent(at(100, 200));
        auto* editor = window()->getTextEditor();
        ASSERT_NE(editor, nullptr);
        EXPECT_TRUE(control->isTypingAutosaved()) << "nothing is typed yet";
        const auto paste = [&](const char* text) {
            gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), text, -1);
            editor->pasteFromClipboard();
            settle();
        };
        paste("half a sen");
        EXPECT_FALSE(control->isTypingAutosaved());
        autosave();
        EXPECT_TRUE(control->isTypingAutosaved());
        EXPECT_EQ(textsIn(file), std::vector<std::string>{"half a sen"});
        EXPECT_EQ(window()->getTextEditor(), editor) << "typing goes on";
        EXPECT_FALSE(control->getUndoRedoHandler()->canUndo());

        paste("tence");
        EXPECT_FALSE(control->isTypingAutosaved());
        control->clearSelectionEndText();
        EXPECT_TRUE(control->getUndoRedoHandler()->isChangedAutosave());
        autosave();
        EXPECT_TRUE(control->isTypingAutosaved());
        EXPECT_EQ(textsIn(file), std::vector<std::string>{"half a sentence"});

        // The text is emptied, but this is undone before the file is written
        const auto place = layer->getElementsView()[0]->getBoundingBox();
        view->onButtonPressEvent(at(place.x + 5, place.y + 5));
        view->onButtonReleaseEvent(at(place.x + 5, place.y + 5));
        editor = window()->getTextEditor();
        ASSERT_NE(editor, nullptr);
        ASSERT_NE(editor->getSession().getOriginal(), nullptr);
        editor->selectAtCursor(TextEditor::SelectType::ALL);
        editor->deleteFromCursor(GTK_DELETE_CHARS, 1);
        settle();
        auto* job = new AutosaveJob(control);
        control->clearSelectionEndText();
        EXPECT_EQ(layer->getElementsView().size(), 0);
        control->getUndoRedoHandler()->undo();
        job->execute();
        settle();
        job->unref();
        EXPECT_EQ(textsIn(file), std::vector<std::string>{"half a sentence"});
        control->deleteLastAutosaveFile();
        fs::remove_all(folder);
    }
};
TEST_F(AutosaveWhileTyping, HasWhatWasTyped) {}

class ShortcutsWithASetsquare: public PageViewTest {
    void check() override {
        control->getActionDatabase()->fireChangeActionState(Action::SETSQUARE, true);
        auto* xournal = window();
        EXPECT_TRUE(xournal->onKeyPressEvent({GDK_KEY_s, static_cast<GdkModifierType>(0), nullptr})) << "resizes it";
        EXPECT_FALSE(xournal->onKeyPressEvent({GDK_KEY_s, GDK_CONTROL_MASK, nullptr})) << "is left for saving";
        control->getActionDatabase()->fireChangeActionState(Action::SETSQUARE, false);
    }
};
TEST_F(ShortcutsWithASetsquare, StillSave) {}
