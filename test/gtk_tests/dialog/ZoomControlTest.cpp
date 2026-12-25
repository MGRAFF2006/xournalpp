#include "control/Control.h"
#include "control/settings/Settings.h"
#include "control/zoom/ZoomControl.h"
#include "gui/GladeSearchpath.h"
#include "gui/MainWindow.h"
#include "gui/XournalView.h"
#include "util/PathUtil.h"

#include "GtkTest.h"
#include "config-test.h"

class ZoomScrollTest: public GtkTest {
    void runTest(GtkApplication* app) override {
        GladeSearchpath gladeSearchPath;
        gladeSearchPath.addSearchDirectory(GET_UI_FOLDER);
        gladeSearchPath.addSearchDirectory(Util::getExePath().parent_path() / "resources-templates");
        Control control(G_APPLICATION(app), &gladeSearchPath);
        MainWindow window(&gladeSearchPath, &control, app);
        control.initWindow(&window, true);
        window.populate(&gladeSearchPath);

        auto* zoom = control.getZoomControl();
        const double step = 1.0 + control.getSettings()->getZoomStepScroll() / 100.;

        // Returns the zoom factor caused by one Ctrl+Scroll event
        const auto scroll = [&](GdkScrollDirection direction, double deltaX = 0.0, double deltaY = 0.0) {
            GdkEventScroll event{};
            event.type = GDK_SCROLL;
            event.state = GDK_CONTROL_MASK;
            event.direction = direction;
            event.delta_x = deltaX;
            event.delta_y = deltaY;
            event.is_stop = direction == GDK_SCROLL_SMOOTH && deltaX == 0.0 && deltaY == 0.0;
            const double before = zoom->getZoom();
            EXPECT_TRUE(onScrolledwindowMainScrollEvent(window.getXournal()->getWidget(), &event, zoom));
            return zoom->getZoom() / before;
        };

        // One wheel notch is one step, whatever the platform reports for it
        EXPECT_NEAR(scroll(GDK_SCROLL_UP), step, 1e-10);
        EXPECT_NEAR(scroll(GDK_SCROLL_DOWN), 1.0 / step, 1e-10);
        EXPECT_NEAR(scroll(GDK_SCROLL_SMOOTH, 0.0, -1.0), step, 1e-10);
        EXPECT_NEAR(scroll(GDK_SCROLL_SMOOTH, 0.0, 1.5), 1.0 / step, 1e-10);

        // Small touchpad deltas add up to one step
        const double start = zoom->getZoom();
        for (int i = 0; i < 10; ++i) {
            scroll(GDK_SCROLL_SMOOTH, 0.0, -0.1);
        }
        EXPECT_NEAR(zoom->getZoom(), start * step, 1e-10);

        // Stop events and horizontal scrolling neither zoom nor leave the zoom-fit mode
        zoom->setZoomFitMode(true);
        EXPECT_DOUBLE_EQ(scroll(GDK_SCROLL_SMOOTH), 1.0);
        EXPECT_DOUBLE_EQ(scroll(GDK_SCROLL_SMOOTH, 1.0), 1.0);
        EXPECT_DOUBLE_EQ(scroll(GDK_SCROLL_LEFT), 1.0);
        EXPECT_TRUE(zoom->isZoomFitMode());
        scroll(GDK_SCROLL_SMOOTH, 0.0, -0.1);
        EXPECT_FALSE(zoom->isZoomFitMode());

        zoom->setZoomPresentationMode(true);
        EXPECT_DOUBLE_EQ(scroll(GDK_SCROLL_UP), 1.0);
    }
};

TEST_F(ZoomScrollTest, zoomIsProportionalToScrollDelta) {}
