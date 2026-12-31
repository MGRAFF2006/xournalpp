/*
 * Xournal++
 *
 * A setsquare controller
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <gtk/gtk.h>

#include "gui/PageView.h"
#include "model/GeometryTool.h"
#include "util/Point.h"

#include "GeometryToolController.h"

class Setsquare;


/**
 * @brief A class that controls a setsquare

 * The setsquare can be moved, rotated and scaled
 * There are methods for translating coordinates
 * and methods to deal with the temporary stroke
 * that is displayed near the longest side or
 * the midpoint to the longest side of the setsquare.
 */

class SetsquareController: public GeometryToolController {
public:
    SetsquareController(XojPageView* view, Setsquare* setsquare);
    ~SetsquareController() override;

public:
    GeometryToolType getType() const override;
};
