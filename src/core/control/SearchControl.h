/*
 * Xournal++
 *
 * Handles text search on a PDF page and in Xournal Texts
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <string>  // for string
#include <vector>  // for vector

#include "model/OverlayBase.h"
#include "model/PageListener.h"
#include "model/PageRef.h"        // for PageRef
#include "model/Point.h"          // for Point
#include "pdf/base/XojPdfPage.h"  // for XojPdfPageSPtr, XojPdfRectangle
#include "util/DispatchPool.h"

namespace xoj::view {
class OverlayView;
class Repaintable;
class SearchResultView;
};  // namespace xoj::view

class SearchControl: public OverlayBase, public PageListener {
public:
    SearchControl(const PageRef& page, XojPdfPageSPtr pdf);
    virtual ~SearchControl();

    bool search(const std::string& text, size_t index, size_t* occurrences, XojPdfRectangle* UpperMostMatch);
    void pageChanged() override;
    void rectChanged(xoj::util::Rectangle<double>&) override { pageChanged(); }
    void rangeChanged(Range&) override { pageChanged(); }
    void elementChanged(const Element*) override { pageChanged(); }
    void elementsChanged(const std::vector<const Element*>&, const Range&) override { pageChanged(); }

    const std::vector<XojPdfRectangle>& getResults();

    const XojPdfRectangle* getHighlightRect();

    const std::shared_ptr<xoj::util::DispatchPool<xoj::view::SearchResultView>>& getViewPool() const {
        return viewPool;
    }

private:
    /// Searches again if the page changed since
    void refresh();

    PageRef page;
    XojPdfPageSPtr pdf;
    std::string currentText;
    XojPdfRectangle* highlightRect = nullptr;
    bool outdated = false;  ///< The page changed. Many changes in a row cost one search, when the results are needed.

    std::vector<XojPdfRectangle> results;
    /// Matches in the PDF behind the page. They stay the same when something is written on the page.
    std::vector<XojPdfRectangle> pdfResults;
    std::string pdfQuery;
    std::shared_ptr<xoj::util::DispatchPool<xoj::view::SearchResultView>> viewPool;
};
