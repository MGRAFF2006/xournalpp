#include "PopplerGlibDocument.h"

#include <array>     // for array
#include <memory>    // for make_shared, unique_ptr
#include <optional>  // for optional

#ifndef _WIN32
#include <cerrno>  // for errno
#include <thread>  // for thread

#include <fcntl.h>      // for open
#include <glib-unix.h>  // for g_unix_open_pipe
#include <unistd.h>     // for read, write, close
#endif

#include <poppler-document.h>  // for poppler_document_get_n_...
#include <poppler-features.h>  // for POPPLER_CHECK_VERSION

#include "util/PathUtil.h"  // for toUri

#include "PopplerGlibPage.h"                  // for PopplerGlibPage
#include "PopplerGlibPageBookmarkIterator.h"  // for PopplerGlibPageBookmark...
#include "filesystem.h"                       // for path

class XojPdfBookmarkIterator;

using std::string;

PopplerGlibDocument::PopplerGlibDocument(): mutex(std::make_shared<std::mutex>()) {}

PopplerGlibDocument::PopplerGlibDocument(const PopplerGlibDocument& doc): document(doc.document), mutex(doc.mutex) {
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
}

auto PopplerGlibDocument::equals(XojPdfDocumentInterface* doc) const -> bool {
    return document == (dynamic_cast<PopplerGlibDocument*>(doc))->document;
}

#if !defined(_WIN32) && !defined(__EMSCRIPTEN__) && POPPLER_CHECK_VERSION(21, 12, 0)
/// Writes all that comes through a pipe into a file. Returns 0 or the error number.
static int drain(int from, const fs::path& file) {
    const int to = open(file.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    int error = to < 0 ? errno : 0;
    std::array<char, 65536> buffer{};
    ssize_t length = 0;
    // After an error, the rest is read as well. The other side would wait otherwise.
    while ((length = read(from, buffer.data(), buffer.size())) > 0 || (length < 0 && errno == EINTR)) {
        for (ssize_t done = 0; error == 0 && done < length;) {
            const ssize_t n = write(to, buffer.data() + done, static_cast<size_t>(length - done));
            if (n >= 0) {
                done += n;
            } else if (errno != EINTR) {
                error = errno;
            }
        }
    }
    if (length < 0 && error == 0) {
        error = errno;
    }
    if (to >= 0 && close(to) != 0 && error == 0) {
        error = errno;
    }
    return error;
}

auto PopplerGlibDocument::save(fs::path const& file, GError** error) const -> bool {
    if (document == nullptr) {
        return false;
    }
    // Poppler does not notice if the disk is full. So it writes into a pipe, and the file is written here.
    int ends[2];
    if (!g_unix_open_pipe(ends, FD_CLOEXEC, error)) {
        return false;
    }
    int failed = 0;
    std::thread writer([&]() { failed = drain(ends[0], file); });
    const bool saved = poppler_document_save_to_fd(document, ends[1], false, error);  // closes this end
    writer.join();
    close(ends[0]);
    if (saved && failed != 0) {
        g_set_error_literal(error, G_FILE_ERROR, g_file_error_from_errno(failed), g_strerror(failed));
    }
    return saved && failed == 0;
}
#else
auto PopplerGlibDocument::save(fs::path const& file, GError** error) const -> bool {
    if (document == nullptr) {
        return false;
    }

    auto uri = Util::toUri(file);
    if (!uri) {
        return false;
    }
    return poppler_document_save(document, uri->c_str(), error);
}
#endif

auto PopplerGlibDocument::load(fs::path const& file, string password, GError** error) -> bool {
    auto uri = Util::toUri(file);
    if (!uri) {
        return false;
    }

    if (document) {
        g_object_unref(document);
    }

    this->document = poppler_document_new_from_file(uri->c_str(), password.c_str(), error);

    return this->document != nullptr;
}

auto PopplerGlibDocument::load(std::unique_ptr<std::string> data, string password, GError** error) -> bool {
    if (document) {
        g_object_unref(document);
    }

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
