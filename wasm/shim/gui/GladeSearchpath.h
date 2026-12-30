/*
 * Stand-in for GladeSearchpath: page styles come from the built-in list.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <string>

#include "filesystem.h"

class GladeSearchpath {
public:
    fs::path findFile(const std::string&, const std::string& file) const { return file; }
};
