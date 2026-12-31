#include "ExportHelper.h"

#include <algorithm>  // for max
#include <memory>
#include <optional>     // for unique_ptr, allocator
#include <stdexcept>  // for invalid_argument, runtime_error
#include <string>     // for string

#include <gio/gio.h>  // for g_file_new_for_commandlin...
#include <glib.h>     // for g_message, g_error

#include "control/jobs/ExportParameters.h"  // for EXPORT_FORMAT
#include "control/jobs/ImageExport.h"       // for ImageExport, EXPORT_GRAPH...
#include "control/jobs/ProgressListener.h"  // for DummyProgressListener
#include "model/Document.h"                 // for Document
#include "pdf/base/XojPdfExport.h"          // for XojPdfExport
#include "pdf/base/XojPdfExportFactory.h"   // for XojPdfExportFactory
#include "util/ElementRange.h"              // for parse, PageRangeVector
#include "util/i18n.h"                      // for _
#include "util/raii/GObjectSPtr.h"          // for GObjectSPtr

#include "filesystem.h"  // for operator==, path

namespace ExportHelper {

void exportImg(Document* doc, fs::path outfile, const char* range, const char* layerRange, int pngDpi, int pngWidth,
               int pngHeight, ExportBackgroundType exportBackground) {

    ExportFormat format = EXPORT_GRAPHICS_PNG;

    if (outfile.extension() == ".svg") {
        format = EXPORT_GRAPHICS_SVG;
    }

    PageRangeVector exportRange;
    if (range) {
        exportRange = ElementRange::parse(range, doc->getPageCount());
    } else {
        exportRange.emplace_back(0, doc->getPageCount() - 1);
    }

    ImageExport imgExport(doc, std::move(outfile), format, exportBackground, exportRange);

    if (format == EXPORT_GRAPHICS_PNG) {
        if (pngDpi > 0) {
            imgExport.setQualityParameter(EXPORT_QUALITY_DPI, pngDpi);
        } else if (pngWidth > 0) {
            imgExport.setQualityParameter(EXPORT_QUALITY_WIDTH, pngWidth);
        } else if (pngHeight > 0) {
            imgExport.setQualityParameter(EXPORT_QUALITY_HEIGHT, pngHeight);
        }
    }

    imgExport.setLayerRange(layerRange);

    imgExport.exportGraphics();

    std::string errorMsg = imgExport.getLastErrorMsg();
    if (!errorMsg.empty()) {
        throw std::runtime_error(errorMsg);
    }

    g_message("%s", _("Image file successfully created"));
}

void exportPdf(Document* doc, const fs::path& output, const char* range, const char* layerRange,
               ExportBackgroundType exportBackground, bool progressiveMode, PdfExportBackend backend) {
    std::unique_ptr<XojPdfExport> pdfe = XojPdfExportFactory::createExport(doc, nullptr, backend);
    pdfe->setExportBackground(exportBackground);

    // Check if we're trying to overwrite the note or its background PDF
    if (doc->isInUse(output)) {
        throw std::invalid_argument{_("Do not overwrite the background PDF! This will cause errors!")};
    }

    pdfe->setLayerRange(layerRange);

    std::optional<PageRangeVector> exportRange;
    if (range) {
        exportRange = ElementRange::parse(range, doc->getPageCount());
    }
    const auto error = pdfe->exportTo(output, exportRange ? &*exportRange : nullptr, progressiveMode);
    if (!error.empty()) {
        throw std::runtime_error{error};
    }

    g_message("%s", _("PDF file successfully created"));
}

}  // namespace ExportHelper
