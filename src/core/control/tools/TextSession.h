/*
 * Xournal++
 *
 * A text while it is being edited: its content, cursor, layout, and what the page gets at the end
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <memory>       // for unique_ptr
#include <optional>     // for optional
#include <string>       // for string
#include <string_view>  // for string_view

#include <cairo.h>        // for cairo_t
#include <pango/pango.h>  // for PangoLayout

#include "model/PageRef.h"
#include "model/Text.h"
#include "model/TextLayout.h"
#include "model/TypedText.h"
#include "undo/UndoAction.h"  // for UndoActionPtr
#include "util/Color.h"
#include "util/Range.h"
#include "util/raii/GObjectSPtr.h"
#include "util/raii/PangoSPtr.h"

class Document;
class Layer;

/**
 * Knows no window, keyboard or clipboard. These belong to the owner, who passes on every change of the content.
 * Places in the text are byte offsets without the preedit string. Coordinates are page coordinates if not said otherwise.
 */
class TextSession {
public:
    /// Edits a text of the page. It stays in its layer, but hidden, until finish()
    TextSession(const PageRef& page, Text* original, Color selectionColor);
    /// Edits a new text
    TextSession(const PageRef& page, std::unique_ptr<Text> text, Color selectionColor);
    ~TextSession();

    TextSession(const TextSession&) = delete;
    TextSession& operator=(const TextSession&) = delete;

    /// The uppermost text of the page's selected layer at this place, or null
    static Text* findText(const PageRef& page, double x, double y);

    /// Its content is only up to date after updateContent()
    Text& getText() const { return *text; }
    /// The text of the page, or null for a new one
    const Text* getOriginal() const { return original; }

    void setContent(std::string content);
    const std::string& getContent() const { return content; }
    /// anchor is the other end of the selection
    void setCursor(int cursor, int anchor);
    int getCursor() const { return cursor; }
    /// What an input method shows at the cursor before it is part of the text. Its cursor counts bytes from its start.
    void setPreedit(std::string preedit, xoj::util::PangoAttrListSPtr attributes, int cursor);

    /// Has to be called after changes to getText()
    void styleChanged();
    /// Takes over changes of the page. Returns whether the text looks different now.
    bool pageChanged();

    /// Wrapping width as displayed, which can be tried out before keepWrapWidth()
    double getWrapWidth() const { return wrapWidth; }
    void tryWrapWidth(double width);
    void keepWrapWidth();
    void resetWrapWidth();

    /// Includes the preedit string
    PangoLayout* getPangoLayout() const;
    const TextLayout& getLayout() const;
    Text::Boxes getBoxes() const { return getLayout().getBoxes(); }
    /// The area that the text covers
    Range getBounds() const;
    /// In text coordinates, i.e. before the transformation. Without wholeCharacter it has no width.
    Range getCursorBox(bool wholeCharacter) const;

    int findPlace(double x, double y) const;
    /// Remembers line and abscissa of the cursor for moveLines()
    void rememberLine();
    /// Goes some lines up or down and keeps the abscissa. Returns nothing if there is no such line.
    std::optional<int> moveLines(int count);

    /// Draws text and selection
    void draw(cairo_t* cr) const;

    void updateContent();

    /// What a recovery file needs to have the text as it is now. Changes nothing.
    TypedText getTypedText() const;
    static bool looksSame(const Text& a, const Text& b);

    /**
     * Puts the text into the selected layer and shows it there, or removes an existing text that is empty now.
     * The document must not be locked. Nothing else may be called afterwards.
     * @return What undoes it, or null if nothing changed
     */
    UndoActionPtr finish(Document& doc);

private:
    void adaptTo(cairo_t* cr) const;

    PageRef page;
    std::unique_ptr<Text> text;  ///< A copy of original, if there is one
    Text* original = nullptr;
    Color selectionColor;

    std::string content;
    int cursor = 0;
    int anchor = 0;

    std::string preedit;
    xoj::util::PangoAttrListSPtr preeditAttributes;
    int preeditCursor = 0;

    mutable xoj::util::GObjectSPtr<PangoLayout> pangoLayout;
    mutable std::unique_ptr<TextLayout> layout;  ///< Null if out of date
    mutable unsigned int contextSerial = 0;      ///< Changes to the Pango context make the rows of layout invalid
    mutable double wrapWidth = Text::NO_WRAP;

    /// What the Pango context was adapted to last
    struct Target {
        cairo_matrix_t matrix{};
        std::unique_ptr<cairo_font_options_t, decltype(&cairo_font_options_destroy)> options{
                nullptr, cairo_font_options_destroy};
    };
    mutable Target target;

    int line = 0;
    int lineX = 0;  ///< In Pango units
};
