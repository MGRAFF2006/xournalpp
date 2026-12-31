/*
 * Xournal++
 *
 * A compass controller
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

class Compass;

/**
 * @brief A class that controls a compass

 * The compass can be moved, rotated and scaled
 * There are methods for translating coordinates
 * and methods to deal with the temporary stroke
 * that is displayed near the the outline of the
 * compass or the marked radius.
 */

class CompassController: public GeometryToolController {
public:
    CompassController(XojPageView* view, Compass* compass);
    ~CompassController() override;

public:
    GeometryToolType getType() const override;
};
