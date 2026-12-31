/*
 * Xournal++
 *
 * A setsquare view
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <cmath>

#include <cairo.h>  // for cairo_t

#include "model/Setsquare.h"  // for Setsquare
#include "util/DispatchPool.h"
#include "view/overlays/BaseStrokeToolView.h"

#include "GeometryToolFace.h"
#include "GeometryToolView.h"

class Stroke;
class OverlayBase;
class ZoomControl;

/**
 * @brief A class that renders a setsquare
 *
 * The setsquare has vertical, horizontal and angular marks.
 * The intersection angle with the x-axis is displayed as well.
 *
 * See the file development/documentation/Setsquare_Readme.md for
 * details how the setsquare is rendered.
 *
 * A temporary stroke is displayed when it is created near the
 * longest side of the setsquare or from a point to the mid point
 * of the longest side of the setsquare.
 */

namespace xoj::view {
class Repaintable;

class SetsquareView: public GeometryToolView {

public:
    SetsquareView(const Setsquare* s, Repaintable* parent, ZoomControl* zoomControl);
    ~SetsquareView() noexcept override;

    void on(FlagDirtyRegionRequest, const Range& rg) override;
    void on(UpdateValuesRequest, double h, double rot, cairo_matrix_t m) override;
    void deleteOn(FinalizationRequest, const Range& rg) override;

private:
    void drawGeometryTool(cairo_t* cr) const override;
    void drawDisplays(cairo_t* cr) const override;

    double rotation = 0.;
    cairo_matrix_t matrix{CM, 0., 0., CM, 0., 0.};
    SetsquareFace face{Setsquare::INITIAL_HEIGHT};

public:
    static constexpr double LINE_WIDTH_IN_CM = GeometryToolFace::LINE_WIDTH_IN_CM;
};
};  // namespace xoj::view
