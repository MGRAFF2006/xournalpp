#include "DocumentView.h"

#include <map>
#include <memory>  // for __shared_ptr_access, uni...
#include <vector>  // for vector

#include <glib.h>  // for g_message

#include "model/Element.h"                   // for Element, ELEMENT_STROKE
#include "model/Layer.h"                     // for Layer
#include "model/Stroke.h"                    // for Stroke
#include "model/XojPage.h"                   // for XojPage
#include "view/DebugShowRepaintBounds.h"     // for IF_DEBUG_REPAINT
#include "view/View.h"                       // for EditionTreatment, NORMAL...
#include "view/background/BackgroundView.h"  // for BackgroundFlags, Backgro...

#include "LayerView.h"    // for LayerView
#include "StrokeBands.h"  // for drawStrokesInBands

/**
 * Mark stroke with Audio
 */
void DocumentView::setMarkAudioStroke(bool markAudioStroke) { this->markAudioStroke = markAudioStroke; }

void DocumentView::setPdfCache(PdfCache* cache) { pdfCache = cache; }

void DocumentView::setThreadCount(unsigned int count) { threadCount = count; }

/// Draws runs of strokes with several threads and everything else as usual, keeping the order
static void drawLayerInBands(const Layer* layer, const xoj::view::Context& ctx, unsigned int threadCount) {
    std::vector<const Stroke*> run;
    auto finishRun = [&]() {
        xoj::view::drawStrokesInBands(run, ctx, threadCount);
        run.clear();
    };
    double minX, minY, maxX, maxY;
    cairo_clip_extents(ctx.cr, &minX, &minY, &maxX, &maxY);
    for (const Element* e: layer->getElementsView()) {
        const auto* stroke = e->getType() == ELEMENT_STROKE ? static_cast<const Stroke*>(e) : nullptr;
        // A stroke that is being erased changes while we draw. It is protected for one thread only.
        if (stroke && !stroke->getErasable()) {
            run.push_back(stroke);
            continue;
        }
        finishRun();
        if (e->intersectsArea(minX, minY, maxX - minX, maxY - minY)) {
            xoj::view::ElementView::createFromElement(e)->draw(ctx);
        }
    }
    finishRun();
}

/**
 * Drawing first step
 * @param page The page to draw
 * @param cr Draw to this context
 * @param dontRenderEditingStroke false to draw currently drawing stroke
 */
void DocumentView::initDrawing(ConstPageRef page, cairo_t* cr, bool dontRenderEditingStroke) {
    this->cr = cr;
    this->page = page;
    this->dontRenderEditingStroke = dontRenderEditingStroke;
}

/**
 * Last step in drawing
 */
void DocumentView::finializeDrawing() {
    IF_DEBUG_REPAINT({
        double minX;
        double maxX;
        double minY;
        double maxY;
        cairo_clip_extents(cr, &minX, &minY, &maxX, &maxY);
        if (minX > 1 || minY > 1 || maxX < page->getWidth() - 1 || maxY < page->getHeight() - 1) {
            g_message("DBG:rerender area: %6.2f < x < %6.2f ; %6.2f < y < %6.2f", minX, maxX, minY, maxY);
            cairo_set_source_rgb(cr, 1, 0, 0);
            cairo_set_line_width(cr, 1);
            cairo_rectangle(cr, minX + 3, minY + 3, maxX - minX - 6, maxY - minY - 6);
            cairo_stroke(cr);
        } else {
            g_message("DBG:rerender complete");
        }
    });

    this->page = nullptr;
    this->cr = nullptr;
}

/**
 * Draw the background
 */
void DocumentView::drawBackground(xoj::view::BackgroundFlags bgFlags) const {
    auto bgView = xoj::view::BackgroundView::createForPage(page, bgFlags, pdfCache);
    bgView->draw(cr);
}

void DocumentView::drawPage(ConstPageRef page, cairo_t* cr, bool dontRenderEditingStroke,
                            xoj::view::BackgroundFlags flags) {
    initDrawing(page, cr, dontRenderEditingStroke);

    drawBackground(flags);

    xoj::view::Context context{cr, (xoj::view::NonAudioTreatment)this->markAudioStroke,
                               (xoj::view::EditionTreatment) !this->dontRenderEditingStroke, xoj::view::NORMAL_COLOR,
                               page->getHighlighterOperator()};
    for (const Layer* layer: page->getLayersView()) {
        if (!layer->isVisible()) {
            continue;
        }
        if (threadCount > 1) {
            drawLayerInBands(layer, context, threadCount);
        } else {
            xoj::view::LayerView(layer).draw(context);
        }
    }

    finializeDrawing();
}


void DocumentView::drawLayersOfPage(const LayerRangeVector& layerRange, ConstPageRef page, cairo_t* cr,
                                    bool dontRenderEditingStroke, xoj::view::BackgroundFlags flags) {
    initDrawing(page, cr, dontRenderEditingStroke);

    drawBackground(flags);

    size_t layerCount = page->getLayerCount();
    std::map<size_t, const Layer*> visibleLayers;

    for (LayerRangeEntry e: layerRange) {
        auto last = e.last;
        if (last >= layerCount) {
            last = layerCount - 1;
        }
        for (size_t x = e.first; x <= last; x++) {
            visibleLayers[x] = page->getLayersView()[x];
        }
    }

    xoj::view::Context context{cr, (xoj::view::NonAudioTreatment)this->markAudioStroke,
                               (xoj::view::EditionTreatment) !this->dontRenderEditingStroke, xoj::view::NORMAL_COLOR,
                               page->getHighlighterOperator()};
    for (auto&& [_, l]: visibleLayers) {
        xoj::view::LayerView layerView(l);
        layerView.draw(context);
    }

    finializeDrawing();
}
