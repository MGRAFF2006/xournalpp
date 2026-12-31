#include "XojPdfExport.h"

#include "util/FileReplacement.h"
#include "util/PathUtil.h"

XojPdfExport::XojPdfExport() = default;

XojPdfExport::~XojPdfExport() = default;

/**
 * Export without background
 */
void XojPdfExport::setExportBackground(ExportBackgroundType exportBackground) {
    // Does nothing in the base class
}

auto XojPdfExport::exportTo(fs::path const& file, const PageRangeVector* range, bool progressiveMode) -> std::string {
    try {
        FileReplacement files;
        const auto written = files.add(Util::resolveLinks(file));
        if (!(range ? createPdf(written, *range, progressiveMode) : createPdf(written, progressiveMode))) {
            return getLastError();
        }
        files.commit();
        return {};
    } catch (const fs::filesystem_error& e) {
        return e.what();
    }
}
