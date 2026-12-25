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
    }
};

TEST_F(ZoomSequenceTest, panWithoutZooming) {}
