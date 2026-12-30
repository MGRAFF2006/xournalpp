#include "XojPdfExportFactory.h"

#include "model/Document.h"

#include "QPdfExport.h"
#include "XojCairoPdfExport.h"  // for XojCairoPdfExport

class XojPdfExport;

XojPdfExportFactory::XojPdfExportFactory() = default;

XojPdfExportFactory::~XojPdfExportFactory() = default;

auto XojPdfExportFactory::createExport(const Document* doc, ProgressListener* listener, PdfExportBackend backend)
        -> std::unique_ptr<XojPdfExport> {
    // QPDF reads the file. A PDF from a package may be in none.
    std::error_code ignored;
    if (fs::is_regular_file(doc->getPdfFile(), ignored)) {
        switch (backend) {
            case PdfExportBackend::DEFAULT:  // fallback to qpdf/podofo/mupdf/cairo in that order
#ifdef ENABLE_QPDF
            case PdfExportBackend::QPDF:
                return std::make_unique<QPdfExport>(doc, listener);
#endif
            case PdfExportBackend::CAIRO:
            default:  // The requested backend has not been included in this build
                return std::make_unique<XojCairoPdfExport>(doc, listener);
        }
    }
    return std::make_unique<XojCairoPdfExport>(doc, listener);
}
