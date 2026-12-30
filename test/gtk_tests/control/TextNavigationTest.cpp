#include <cmath>

#include <config-test.h>

#include "../dialog/GtkTest.h"
#include "control/Control.h"
#include "control/ToolHandler.h"
#include "control/settings/Settings.h"
#include "control/tools/TextEditor.h"
#include "control/zoom/ZoomControl.h"
#include "gui/GladeSearchpath.h"
#include "gui/Layout.h"
#include "gui/MainWindow.h"
#include "gui/XournalView.h"
#include "gui/inputdevices/InputEvents.h"
#include "model/Document.h"
#include "model/DocumentChangeType.h"
#include "model/Stroke.h"
#include "model/XojPage.h"
#include "undo/InsertUndoAction.h"
#include "undo/MoveUndoAction.h"

bool onScrolledwindowMainScrollEvent(GtkWidget*, GdkEventScroll*, ZoomControl*);
bool onTouchpadPinchEvent(GtkWidget*, GdkEventTouchpadPinch*, ZoomControl*);

class TextNavigation: public GtkTest {
    void runTest(GtkApplication* app) override {
        GladeSearchpath paths;
        paths.addSearchDirectory(GET_UI_FOLDER);
        paths.addSearchDirectory(GET_GENERATED_RESOURCES);
        Control control(G_APPLICATION(app), &paths);
        MainWindow window(&paths, &control, app);
        control.initWindow(&window, true);
        control.enableAutosave(false);
        window.populate(&paths);
        auto page = std::make_shared<XojPage>(900, 1600);
        control.getDocument()->addPage(page);
        control.fireDocumentChanged(DOCUMENT_CHANGE_COMPLETE);
        window.show(nullptr);
        for (int i = 0; i < 100 && g_main_context_pending(nullptr); ++i) g_main_context_iteration(nullptr, false);
        auto* view = window.getXournal();
        view->layoutPages();
        auto* widget = view->getWidget();
        auto* zoom = control.getZoomControl();
        zoom->setZoomFitMode(false);
        control.getSettings()->setZoomStepScroll(1);  // percent
        zoom->startZoomSequence({200, 200});
        zoom->zoomSequenceChange(2, false);
        zoom->endZoomSequence();
        auto* layout = view->getLayout();
        layout->scrollAbs(200, 300);

        GdkEventScroll scroll{};
        scroll.type = GDK_SCROLL;
        scroll.state = GDK_CONTROL_MASK;
        scroll.direction = GDK_SCROLL_SMOOTH;
        scroll.x = scroll.y = 200;
        scroll.delta_y = -0.1;
        const double start = zoom->getZoom();
        for (int i = 0; i < 10; ++i) ASSERT_TRUE(onScrolledwindowMainScrollEvent(widget, &scroll, zoom));
        EXPECT_NEAR(zoom->getZoom(), start * std::pow(1.01, 1), 1e-10);
        scroll.delta_y = 0.1;
        for (int i = 0; i < 10; ++i) onScrolledwindowMainScrollEvent(widget, &scroll, zoom);
        EXPECT_NEAR(zoom->getZoom(), start, 1e-10);
        scroll.delta_y = 0;
        onScrolledwindowMainScrollEvent(widget, &scroll, zoom);
        EXPECT_DOUBLE_EQ(zoom->getZoom(), start);
        scroll.delta_y = 3;
        scroll.is_stop = true;
        onScrolledwindowMainScrollEvent(widget, &scroll, zoom);
        EXPECT_DOUBLE_EQ(zoom->getZoom(), start);

        layout->scrollAbs(200, 300);
        const auto initial = zoom->getVisibleRect();
        GdkEventTouchpadPinch pinch{};
        pinch.type = GDK_TOUCHPAD_PINCH;
        pinch.n_fingers = 2;
        pinch.x = pinch.y = 200;
        pinch.phase = GDK_TOUCHPAD_GESTURE_PHASE_BEGIN;
        onTouchpadPinchEvent(widget, &pinch, zoom);
        pinch.phase = GDK_TOUCHPAD_GESTURE_PHASE_UPDATE;
        pinch.scale = 1;
        pinch.dx = 0.25;
        pinch.dy = 0.5;
        onTouchpadPinchEvent(widget, &pinch, zoom);
        auto moved = zoom->getVisibleRect();
        EXPECT_NEAR(moved.x, initial.x - 0.25, 1e-6);
        EXPECT_NEAR(moved.y, initial.y - 0.5, 1e-6);
        pinch.scale = 1.05;
        onTouchpadPinchEvent(widget, &pinch, zoom);
        EXPECT_NEAR(zoom->getZoom(), start * 1.05, 1e-10);
        pinch.phase = GDK_TOUCHPAD_GESTURE_PHASE_CANCEL;
        onTouchpadPinchEvent(widget, &pinch, zoom);
        EXPECT_NEAR(zoom->getZoom(), start, 1e-10);
        EXPECT_NEAR(zoom->getVisibleRect().x, initial.x, 1e-6);
        EXPECT_NEAR(zoom->getVisibleRect().y, initial.y, 1e-6);
        EXPECT_FALSE(zoom->isZoomSequenceActive());
        pinch.phase = GDK_TOUCHPAD_GESTURE_PHASE_BEGIN;
        onTouchpadPinchEvent(widget, &pinch, zoom);
        pinch.phase = GDK_TOUCHPAD_GESTURE_PHASE_UPDATE;
        pinch.scale = 100;
        pinch.dx = pinch.dy = 0;
        onTouchpadPinchEvent(widget, &pinch, zoom);
        const auto limitPosition = zoom->getVisibleRect();
        const double limitZoom = zoom->getZoom();
        pinch.dx = 0.25;
        pinch.dy = 0.5;
        onTouchpadPinchEvent(widget, &pinch, zoom);
        EXPECT_DOUBLE_EQ(zoom->getZoom(), limitZoom);
        EXPECT_NEAR(zoom->getVisibleRect().x, limitPosition.x - 0.25, 1e-6);
        EXPECT_NEAR(zoom->getVisibleRect().y, limitPosition.y - 0.5, 1e-6);
        pinch.phase = GDK_TOUCHPAD_GESTURE_PHASE_END;
        onTouchpadPinchEvent(widget, &pinch, zoom);
        EXPECT_FALSE(zoom->isZoomSequenceActive());

        control.selectTool(TOOL_TEXT);
        ASSERT_TRUE(g_action_map_lookup_action(G_ACTION_MAP(control.getGtkWindow()), "text-follow-page"));
        ASSERT_TRUE(g_action_map_lookup_action(G_ACTION_MAP(control.getGtkWindow()), "text-flow-drawings"));
        auto* layer = page->getSelectedLayer();
        auto stroke = std::make_unique<Stroke>();
        stroke->setWidth(2);
        stroke->addPoint(Point(72, 80));
        stroke->addPoint(Point(500, 150));
        auto* drawing = stroke.get();
        layer->addElement(std::move(stroke));
        page->fireElementChanged(drawing);
        const std::string content = "Typed äöü text flows around a drawing. Caret, selection, and clipboard use the "
                                    "same layout.\nA new paragraph.";
        {
            TextEditor editor(&control, page, widget, 72, 90);
            editor.setFollowPage(true);
            editor.setFlowAroundDrawings(true);
            gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), content.c_str(), -1);
            editor.pasteFromClipboard();
            for (int i = 0; i < 100 && g_main_context_pending(nullptr); ++i) g_main_context_iteration(nullptr, false);
            EXPECT_EQ(pango_layout_get_text(editor.getUpToDateLayout()), content);
            const auto wrapped = editor.getTextLayout().indexToPos(0);
            EXPECT_GT(wrapped.x, 400 * PANGO_SCALE);
            const auto originalCursor = editor.getCursorBox();
            GdkEvent* event = gdk_event_new(GDK_KEY_PRESS);
            event->key.window = GDK_WINDOW(g_object_ref(gtk_widget_get_window(widget)));
            event->key.keyval = GDK_KEY_Home;
            event->key.state = GDK_CONTROL_MASK;
            editor.onKeyPressEvent({GDK_KEY_Home, GDK_CONTROL_MASK, event});
            gdk_event_free(event);
            EXPECT_LT(editor.getCursorBox().minY, originalCursor.minY);
            auto press = [&](guint keyval) {
                auto* key = gdk_event_new(GDK_KEY_PRESS);
                key->key.window = GDK_WINDOW(g_object_ref(gtk_widget_get_window(widget)));
                key->key.keyval = keyval;
                editor.onKeyPressEvent({keyval, static_cast<GdkModifierType>(0), key});
                gdk_event_free(key);
            };
            const auto firstCursor = editor.getCursorBox();
            press(GDK_KEY_Down);
            EXPECT_GT(editor.getCursorBox().minY, firstCursor.minY);
            press(GDK_KEY_Up);
            EXPECT_NEAR(editor.getCursorBox().minY, firstCursor.minY, 0.002);
            press(GDK_KEY_dead_acute);
            press(GDK_KEY_e);
            EXPECT_EQ(std::string(pango_layout_get_text(editor.getUpToDateLayout())), "é" + content);
            press(GDK_KEY_BackSpace);
            EXPECT_EQ(std::string(pango_layout_get_text(editor.getUpToDateLayout())), content);
            editor.selectAtCursor(TextEditor::SelectType::ALL);
            editor.copyToClipboard();
            auto* copied = gtk_clipboard_wait_for_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD));
            ASSERT_NE(copied, nullptr);
            EXPECT_EQ(std::string(copied), content);
            g_free(copied);
            drawing->move(500, 0);
            page->fireElementChanged(drawing);
            MoveUndoAction move(layer, page, {drawing}, 500, 0, layer, page);
            EXPECT_EQ(editor.getTextLayout().indexToPos(0).x, 0);
            ASSERT_TRUE(move.undo(&control));
            EXPECT_EQ(editor.getTextLayout().indexToPos(0).x, wrapped.x);
            ASSERT_TRUE(move.redo(&control));
            EXPECT_EQ(editor.getTextLayout().indexToPos(0).x, 0);
            InsertUndoAction insertion(page, layer, drawing);
            ASSERT_TRUE(insertion.undo(&control));
            EXPECT_EQ(editor.getTextLayout().indexToPos(0).x, 0);
            ASSERT_TRUE(insertion.redo(&control));
        }
        auto* saved = dynamic_cast<const Text*>(layer->getElementsView().back());
        ASSERT_NE(saved, nullptr);
        EXPECT_EQ(saved->getText(), content);
        EXPECT_TRUE(saved->getFollowPage());
        EXPECT_TRUE(saved->getFlowAroundDrawings());
    }
};

TEST_F(TextNavigation, SmoothInputAndLiveTextEditing) {}
