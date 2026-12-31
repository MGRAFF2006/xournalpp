#include "CompassController.h"

#include "model/Compass.h"  // for Compass

CompassController::CompassController(XojPageView* view, Compass* compass): GeometryToolController(view, compass) {}

CompassController::~CompassController() = default;

auto CompassController::getType() const -> GeometryToolType { return GeometryToolType::COMPASS; }
