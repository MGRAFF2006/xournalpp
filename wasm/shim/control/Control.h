/*
 * Stand-in for Control: undo actions only need the document and page notifications.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <cstddef>

#include "model/Document.h"

struct GtkWindow;

class Control {
public:
    explicit Control(Document* doc): doc(doc) {}
    Document* getDocument() const { return doc; }
    GtkWindow* getGtkWindow() const { return nullptr; }
    void firePageChanged(size_t) {}
    void firePageSizeChanged(size_t) {}

private:
    Document* doc;
};
