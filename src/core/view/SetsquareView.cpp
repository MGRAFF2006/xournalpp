#include "SetsquareView.h"

#include <algorithm>  // for max, min
#include <cmath>      // for isnan, sqrt, cos, sin, atan2
#include <iomanip>
#include <sstream>
#include <utility>  // for move

#include <glib.h>  // for g_error, g_warning

#include "model/Setsquare.h"          // for Setsquare
#include "model/Stroke.h"             // for Stroke
#include "util/Assert.h"              // for xoj_assert
#include "util/raii/CairoWrappers.h"  // for CairoSaveGuard
#include "util/safe_casts.h"          // for floor_cast
#include "view/Repaintable.h"         // for Repaintable
#include "view/View.h"                // for Context

#include "StrokeView.h"  // for StrokeView

using namespace xoj::view;

SetsquareView::SetsquareView(const Setsquare* setsquare, Repaintable* parent, ZoomControl* zoomControl):
        GeometryToolView(setsquare, parent, zoomControl) {
    this->registerToPool(setsquare->getViewPool());
}

SetsquareView::~SetsquareView() noexcept { this->unregisterFromPool(); };

void SetsquareView::on(FlagDirtyRegionRequest, const Range& rg) { this->parent->flagDirtyRegion(rg); }

void SetsquareView::on(UpdateValuesRequest, double h, double rot, cairo_matrix_t m) {
    xoj_assert_message(h > 0, "Non-positive setsquare height");
    face = SetsquareFace(h);
    rotation = rot;
    matrix = m;
}

void SetsquareView::deleteOn(SetsquareView::FinalizationRequest, const Range& rg) {
    this->parent->drawAndDeleteToolView(this, rg);
}

void SetsquareView::drawGeometryTool(cairo_t* cr) const { face.draw(cr); }

void SetsquareView::drawDisplays(cairo_t* cr) const {
    xoj::util::CairoSaveGuard saveGuard(cr);
    cairo_transform(cr, &matrix);
    face.drawRotation(cr, rotation);
}
