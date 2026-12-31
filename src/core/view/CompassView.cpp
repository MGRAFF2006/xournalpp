#include "CompassView.h"

#include <algorithm>  // for max, min
#include <cmath>      // for isnan, sqrt, cos, sin, atan2
#include <iomanip>
#include <sstream>
#include <utility>  // for move

#include <glib.h>  // for g_error, g_warning

#include "model/Compass.h"            // for Compass
#include "model/Stroke.h"             // for Stroke
#include "util/Assert.h"              // for xoj_assert
#include "util/raii/CairoWrappers.h"  // for CairoSaveGuard
#include "util/safe_casts.h"          // for round_cast
#include "view/Repaintable.h"         // for Repaintable
#include "view/View.h"                // for Context

#include "StrokeView.h"  // for StrokeView

using namespace xoj::view;

CompassView::CompassView(const Compass* compass, Repaintable* parent, ZoomControl* zoomControl):
        GeometryToolView(compass, parent, zoomControl) {
    this->registerToPool(compass->getViewPool());
}

CompassView::~CompassView() noexcept { this->unregisterFromPool(); };


void CompassView::on(FlagDirtyRegionRequest, const Range& rg) { this->parent->flagDirtyRegion(rg); }

void CompassView::on(UpdateValuesRequest, double h, double rot, cairo_matrix_t m) {
    xoj_assert_message(h > 0, "Non-positive compass height");
    face = CompassFace(h);
    rotation = rot;
    matrix = m;
}

void CompassView::deleteOn(CompassView::FinalizationRequest, const Range& rg) {
    this->parent->drawAndDeleteToolView(this, rg);
}

void CompassView::drawGeometryTool(cairo_t* cr) const { face.draw(cr); }

void CompassView::drawDisplays(cairo_t* cr) const {
    xoj::util::CairoSaveGuard saveGuard(cr);
    cairo_transform(cr, &matrix);
    face.drawRotation(cr, rotation);
}
