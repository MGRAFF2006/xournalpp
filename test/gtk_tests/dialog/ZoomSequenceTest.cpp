#include <memory>

#include "control/Control.h"
#include "control/zoom/ZoomControl.h"
#include "gui/GladeSearchpath.h"
#include "gui/Layout.h"
#include "gui/MainWindow.h"
#include "gui/XournalView.h"
#include "gui/scroll/ScrollHandling.h"
#include "model/Document.h"
#include "model/XojPage.h"
#include "util/PathUtil.h"

#include "GtkTest.h"
#include "config-test.h"

class ZoomSequenceTest: public GtkTest {
    void runTest(GtkApplication* app) override {
        GladeSearchpath gladeSearchPath;
        gladeSearchPath.addSearchDirectory(GET_UI_FOLDER);
        gladeSearchPath.addSearchDirectory(Util::getExePath().parent_path() / "resources-templates");
        Control control(G_APPLICATION(app), &gladeSearchPath);
        MainWindow window(&gladeSearchPath, &control, app);
        control.initWindow(&window, true);
        window.populate(&gladeSearchPath);
        control.getDocument()->addPage(std::make_shared<XojPage>(2000, 2000));
        control.fireDocumentChanged(DOCUMENT_CHANGE_COMPLETE);

        // The window is never shown, so set the visible area by hand
        auto* scrollHandling = window.getXournal()->getScrollHandling();
        gtk_adjustment_configure(scrollHandling->getHorizontal(), 0, 0, 20000, 1, 10, 400);
        gtk_adjustment_configure(scrollHandling->getVertical(), 0, 0, 20000, 1, 10, 400);

        auto* zoom = control.getZoomControl();
        zoom->setZoomFitMode(false);
        zoom->setZoom(2.0);
        window.getXournal()->getLayout()->scrollAbs(500, 500);

        const auto expectPosition = [&](double x, double y) {
            const auto rect = zoom->getVisibleRect();
            EXPECT_NEAR(rect.x, x, 1e-6);
            EXPECT_NEAR(rect.y, y, 1e-6);
        };
        expectPosition(500, 500);

        // The view follows the fingers even if the zoom level does not change
        zoom->startZoomSequence({200, 200});
        zoom->zoomSequenceChange(1.0, true, {10, 20});
        expectPosition(490, 480);
        zoom->endZoomSequence();

        const auto pinch = [&](GdkTouchpadGesturePhase phase, double scale = 1.0, double dx = 0.0, double dy = 0.0) {
            GdkEventTouchpadPinch event{};
            event.type = GDK_TOUCHPAD_PINCH;
            event.phase = phase;
            event.n_fingers = 2;
            event.x = event.y = 200;
            event.scale = scale;
            event.dx = dx;
            event.dy = dy;
            EXPECT_TRUE(onTouchpadPinchEvent(window.getXournal()->getWidget(), &event, zoom));
        };

        // Touchpad pinch gestures pan too, including at the maximal zoom level
        pinch(GDK_TOUCHPAD_GESTURE_PHASE_BEGIN);
        pinch(GDK_TOUCHPAD_GESTURE_PHASE_UPDATE, 1.0, 10, 20);
        expectPosition(480, 460);
        pinch(GDK_TOUCHPAD_GESTURE_PHASE_UPDATE, 100.0);
        const auto atLimit = zoom->getVisibleRect();
        pinch(GDK_TOUCHPAD_GESTURE_PHASE_UPDATE, 100.0, 10, 20);
        expectPosition(atLimit.x - 10, atLimit.y - 20);

        // Cancelling restores both the zoom level and the position
        pinch(GDK_TOUCHPAD_GESTURE_PHASE_CANCEL);
        EXPECT_DOUBLE_EQ(zoom->getZoom(), 2.0);
        expectPosition(490, 480);

        // Same if only the position changed
        pinch(GDK_TOUCHPAD_GESTURE_PHASE_BEGIN);
        pinch(GDK_TOUCHPAD_GESTURE_PHASE_UPDATE, 1.0, 10, 20);
        pinch(GDK_TOUCHPAD_GESTURE_PHASE_CANCEL);
        expectPosition(490, 480);
    }
};

TEST_F(ZoomSequenceTest, panWithoutZooming) {}
