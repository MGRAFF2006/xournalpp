/*
 * Stand-in for ToolHandler: the eraser only asks for its kind and size.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include "control/ToolEnums.h"

class ToolHandler {
public:
    double getThickness() const { return halfEraserSize; }
    EraserType getEraserType() const { return eraserType; }

    double halfEraserSize = 5;
    EraserType eraserType = ERASER_TYPE_DEFAULT;
};
