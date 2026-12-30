#include "SearchControl.h"

#include <memory>   // for __shared_ptr_access
#include <utility>  // for move

#include "model/Element.h"                   // for Element, ELEMENT_TEXT
#include "model/Layer.h"                     // for Layer
#include "model/Text.h"                      // for Text
#include "model/XojPage.h"                   // for XojPage
#include "view/overlays/SearchResultView.h"  // for SEARCH_CHANGED_NOTIFICATION

SearchControl::SearchControl(const PageRef& page, XojPdfPageSPtr pdf):
        page(page),
        pdf(std::move(pdf)),
        viewPool(std::make_shared<xoj::util::DispatchPool<xoj::view::SearchResultView>>()) {
    registerToHandler(page);
}

SearchControl::~SearchControl() = default;

void SearchControl::pageChanged() {
    if (currentText.empty() || outdated) {
        return;
    }
    outdated = true;
    viewPool->dispatch(xoj::view::SearchResultView::SEARCH_CHANGED_NOTIFICATION);
}

auto SearchControl::getResults() -> const std::vector<XojPdfRectangle>& {
    refresh();
    return results;
}

auto SearchControl::getHighlightRect() -> const XojPdfRectangle* {
    refresh();
    return highlightRect;
}

void SearchControl::refresh() {
    if (!outdated) {
        return;
    }
    const size_t index = highlightRect ? static_cast<size_t>(highlightRect - results.data()) + 1 : 0;
    XojPdfRectangle current;  // asking for it keeps the highlight
    search(std::string(currentText), index, nullptr, &current);
}

auto SearchControl::search(const std::string& text, size_t index, size_t* occurrences, XojPdfRectangle* matchRect)
        -> bool {
    this->highlightRect = nullptr;
    const bool pageIsSame = !std::exchange(this->outdated, false);
    if (text.empty()) {
        this->currentText.clear();
        if (!this->results.empty()) {
            this->results.clear();
            this->viewPool->dispatch(xoj::view::SearchResultView::SEARCH_CHANGED_NOTIFICATION);
        }
        return true;
    }

    if (text != this->currentText || !pageIsSame) {
        this->results.clear();
        this->currentText = text;

        if (this->pdf) {
            if (text != this->pdfQuery) {
                this->pdfQuery = text;
                this->pdfResults = this->pdf->findText(text);
            }
            this->results = this->pdfResults;
        }

        for (Layer* l: this->page->getLayers()) {
            if (!l->isVisible()) {
                continue;
            }

            for (auto&& e: l->getElementsView()) {
                if (e->getType() == ELEMENT_TEXT) {
                    const Text* t = dynamic_cast<const Text*>(e);

                    std::vector<XojPdfRectangle> textResult = t->findText(text);
                    this->results.insert(this->results.end(), textResult.begin(), textResult.end());
                }
            }
        }
    }

    this->viewPool->dispatch(xoj::view::SearchResultView::SEARCH_CHANGED_NOTIFICATION);
    if (occurrences) {
        *occurrences = this->results.size();
    }
    bool found;
    if (index - 1 >= this->results.size()) {
        if (matchRect) {
            *matchRect = XojPdfRectangle(0, 0, 0, 0);
        }
        found = false;
    } else {
        if (matchRect) {
            this->highlightRect = &this->results[index - 1];
            *matchRect = *this->highlightRect;
        }
        found = true;
    }
    return found;
}
