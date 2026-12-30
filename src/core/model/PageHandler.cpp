#include "PageHandler.h"

#include "PageListener.h"  // for PageListener

namespace xoj::util {
template <class T>
class Rectangle;
}  // namespace xoj::util

using xoj::util::Rectangle;

PageHandler::PageHandler() = default;

PageHandler::~PageHandler() = default;

void PageHandler::addListener(PageListener* l) { this->listeners.push_back(l); }

void PageHandler::removeListener(PageListener* l) { this->listeners.remove(l); }

void PageHandler::fireRectChanged(Rectangle<double>& rect) {
    if (prepareTextLayoutChange()) {
        for (PageListener* pl: listeners) pl->pageChanged();
        return;
    }
    for (PageListener* pl: this->listeners) {
        pl->rectChanged(rect);
    }
}

void PageHandler::fireRangeChanged(Range& range) {
    if (prepareTextLayoutChange()) {
        for (PageListener* pl: listeners) pl->pageChanged();
        return;
    }
    for (PageListener* pl: this->listeners) {
        pl->rangeChanged(range);
    }
}

void PageHandler::fireElementChanged(const Element* elem) {
    if (prepareTextLayoutChange()) {
        for (PageListener* pl: listeners) pl->pageChanged();
        return;
    }
    for (PageListener* pl: this->listeners) {
        pl->elementChanged(elem);
    }
}

void PageHandler::fireElementsChanged(const std::vector<const Element*>& elements, Range range) {
    if (prepareTextLayoutChange()) {
        for (PageListener* pl: listeners) pl->pageChanged();
        return;
    }
    for (PageListener* pl: this->listeners) {
        pl->elementsChanged(elements, range);
    }
}

void PageHandler::firePageChanged(bool documentAlreadyLocked) {
    prepareTextLayoutChange(documentAlreadyLocked);
    for (PageListener* pl: this->listeners) {
        pl->pageChanged();
    }
}
