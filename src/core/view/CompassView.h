/*
 * Xournal++
 *
 * A Compass view
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <cairo.h>  // for cairo_t

#include "model/Compass.h"  // for Compass
#include "util/DispatchPool.h"
#include "util/safe_casts.h"  // for floor_cast
#include "view/overlays/BaseStrokeToolView.h"

#include "GeometryToolFace.h"
#include "GeometryToolView.h"

class Stroke;
class OverlayBase;
class ZoomControl;

/**
 * @brief A class that renders a compass
 *
 * The compass has vertical, horizontal and angular marks.
 * The intersection angle with the x-axis is displayed as well.
 *
 * See the file development/documentation/Compass_Readme.md for
 * details how the Compass is rendered.
 *
 * A temporary stroke is displayed when it is created near the
 * outline of the Compass or at the marked radius (with angle 0).
 */

namespace xoj::view {
class Repaintable;

class CompassView: public GeometryToolView {

public:
    CompassView(const Compass* s, Repaintable* parent, ZoomControl* zoomControl);
    ~CompassView() noexcept override;

    void on(FlagDirtyRegionRequest, const Range& rg) override;
    void on(UpdateValuesRequest, double h, double rot, cairo_matrix_t m) override;
    void deleteOn(FinalizationRequest, const Range& rg) override;

private:
    void drawGeometryTool(cairo_t* cr) const override;
    void drawDisplays(cairo_t* cr) const override;

    double rotation = 0.;
    cairo_matrix_t matrix{CM, 0., 0., CM, 0., 0.};
    CompassFace face{Compass::INITIAL_HEIGHT};

public:
    static constexpr double LINE_WIDTH_IN_CM = GeometryToolFace::LINE_WIDTH_IN_CM;
};
};  // namespace xoj::view
