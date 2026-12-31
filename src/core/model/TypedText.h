/*
 * Xournal++
 *
 * A text that is being edited, as it is at one moment
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <memory>  // for shared_ptr

class Layer;
class Text;

/// For recovery files. The page only has it once editing ends.
struct TypedText {
    const Layer* layer = nullptr;
    const Text* original = nullptr;    ///< The text of the layer that it replaces, or null for a new one
    const Text* edited = nullptr;      ///< What the layer gets at the end. Then it is no longer needed here
    std::shared_ptr<const Text> text;  ///< A copy of it. Null if there is nothing to save
};
