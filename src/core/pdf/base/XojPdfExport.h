/*
 * Xournal++
 *
 * PDF Document Export Abstraction Interface
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <string>

#include "control/jobs/ExportParameters.h"
#include "util/ElementRange.h"

#include "filesystem.h"

class XojPdfExport {
public:
    XojPdfExport();
    virtual ~XojPdfExport();

public:
    virtual bool createPdf(fs::path const& file, bool progressiveMode) = 0;
    virtual bool createPdf(fs::path const& file, const PageRangeVector& range, bool progressiveMode) = 0;
    virtual std::string getLastError() = 0;

    /// Like createPdf(), but a file that is there already stays as it was if anything fails
    /// @return The error, or an empty text. Without range, all pages are exported.
    std::string exportTo(fs::path const& file, const PageRangeVector* range, bool progressiveMode);

    /**
     * Export without background
     */
    virtual void setExportBackground(ExportBackgroundType exportBackground);

    /**
     * @brief Select layers to export by parsing str
     * @param rangeStr A string parsed to get a list of layers
     */
    virtual void setLayerRange(const char* rangeStr) = 0;

private:
};
