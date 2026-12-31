#include "SetsquareController.h"

#include "model/Setsquare.h"  // for Setsquare

SetsquareController::SetsquareController(XojPageView* view, Setsquare* setsquare):
        GeometryToolController(view, setsquare) {}

SetsquareController::~SetsquareController() = default;

auto SetsquareController::getType() const -> GeometryToolType { return GeometryToolType::SETSQUARE; }
