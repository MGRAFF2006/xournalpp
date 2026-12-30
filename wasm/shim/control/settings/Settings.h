/*
 * Stand-in for Settings: PdfCache only asks for its limits.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

class Settings {
public:
    int getPdfPageCacheSize() const { return 3; }
    double getPDFPageRerenderThreshold() const { return 5.0; }
};
