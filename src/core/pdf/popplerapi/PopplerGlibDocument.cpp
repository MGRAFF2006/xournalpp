#include "PopplerGlibDocument.h"

#include <array>     // for array
#include <fstream>   // for ifstream
#include <memory>    // for make_shared, unique_ptr
#include <optional>  // for optional
#include <string_view>  // for string_view
#include <system_error>  // for error_code

#include <poppler-document.h>  // for poppler_document_get_n_...

#include "util/PathUtil.h"  // for toUri
#include "util/i18n.h"      // for _

#include "PopplerGlibPage.h"                  // for PopplerGlibPage
#include "PopplerGlibPageBookmarkIterator.h"  // for PopplerGlibPageBookmark...
#include "filesystem.h"                       // for path

class XojPdfBookmarkIterator;

using std::string;

PopplerGlibDocument::PopplerGlibDocument(): mutex(std::make_shared<std::mutex>()) {}

PopplerGlibDocument::PopplerGlibDocument(const PopplerGlibDocument& doc): document(doc.document), mutex(doc.mutex), contentSize(doc.contentSize) {
    if (document) {
        g_object_ref(document);
    }
}

PopplerGlibDocument::~PopplerGlibDocument() {
    if (document) {
        g_object_unref(document);
        document = nullptr;
    }
}

void PopplerGlibDocument::assign(XojPdfDocumentInterface* doc) {
    if (document) {
        g_object_unref(document);
    }

    auto* popplerdoc = dynamic_cast<PopplerGlibDocument*>(doc);
    document = popplerdoc->document;
    if (document) {
        g_object_ref(document);
    }

    mutex = popplerdoc->mutex;
    contentSize = popplerdoc->contentSize;
}

auto PopplerGlibDocument::equals(XojPdfDocumentInterface* doc) const -> bool {
    return document == (dynamic_cast<PopplerGlibDocument*>(doc))->document;
}

auto PopplerGlibDocument::save(fs::path const& file, GError** error) const -> bool {
    if (document == nullptr) {
        return false;
    }

    auto uri = Util::toUri(file);
    if (!uri) {
        return false;
    }
    if (!poppler_document_save(document, uri->c_str(), error)) {
        return false;
    }
    // Poppler does not notice if the disk is full. It copies the PDF, so the size tells.
    std::error_code failed;
    if (const auto written = fs::file_size(file, failed); failed || written < contentSize) {
        g_set_error_literal(error, G_FILE_ERROR, G_FILE_ERROR_NOSPC, _("The file is incomplete. Is the disk full?"));
        return false;
    }
    return true;
}

/// Size without anything in front of the PDF, which Poppler leaves out
static uintmax_t sizeOfPdf(std::string_view start, uintmax_t size) {
    const auto header = start.substr(0, 1024).find("%PDF-");
    return header == std::string_view::npos ? 0 : size - header;
}

auto PopplerGlibDocument::load(fs::path const& file, string password, GError** error) -> bool {
    auto uri = Util::toUri(file);
    if (!uri) {
        return false;
    }

    if (document) {
        g_object_unref(document);
    }

    std::array<char, 1024> start{};
    std::ifstream in(file, std::ios::binary);
    in.read(start.data(), start.size());
    std::error_code failed;
    const auto size = fs::file_size(file, failed);
    this->contentSize = failed ? 0 : sizeOfPdf({start.data(), static_cast<size_t>(in.gcount())}, size);

    this->document = poppler_document_new_from_file(uri->c_str(), password.c_str(), error);

    return this->document != nullptr;
}

auto PopplerGlibDocument::load(std::unique_ptr<std::string> data, string password, GError** error) -> bool {
    if (document) {
        g_object_unref(document);
    }

    this->contentSize = sizeOfPdf(*data, data->size());
    GBytes* bytes = g_bytes_new_with_free_func(
            data->data(), data->size(), [](gpointer d) { delete reinterpret_cast<std::string*>(d); }, data.get());
    data.release();  // the string will be deleted with the bytes object
    this->document = poppler_document_new_from_bytes(bytes, password.c_str(), error);
    g_bytes_unref(bytes);  // a reference is now held by the document

    return this->document != nullptr;
}

auto PopplerGlibDocument::isLoaded() const -> bool { return this->document != nullptr; }

void PopplerGlibDocument::reset() {
    if (document) {
        g_object_unref(document);
        document = nullptr;
    }
}

auto PopplerGlibDocument::getPage(size_t page) const -> XojPdfPageSPtr {
    if (document == nullptr) {
        return nullptr;
    }

    PopplerPage* pg = poppler_document_get_page(document, int(page));
    if (pg == nullptr) {
        return nullptr;
    }
    XojPdfPageSPtr pageptr = std::make_shared<PopplerGlibPage>(pg, document, mutex);
    g_object_unref(pg);

    return pageptr;
}

auto PopplerGlibDocument::getPageCount() const -> size_t {
    if (document == nullptr) {
        return 0;
    }

    return size_t(poppler_document_get_n_pages(document));
}

auto PopplerGlibDocument::getContentsIter() const -> XojPdfBookmarkIterator* {
    if (document == nullptr) {
        return nullptr;
    }

    PopplerIndexIter* iter = poppler_index_iter_new(document);

    if (iter == nullptr) {
        return nullptr;
    }

    return new PopplerGlibPageBookmarkIterator(iter, document);
}
