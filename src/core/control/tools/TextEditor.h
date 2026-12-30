/*
 * Xournal++
 *
 * Text editor gui (for Text Tool)
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <string>  // for string

#include <gdk/gdk.h>      // for GdkEventKey
#include <glib.h>         // for gint, gboolean, gchar
#include <gtk/gtk.h>      // for GtkIMContext, GtkTextIter, GtkWidget
#include <pango/pango.h>  // for PangoAttrList, PangoLayout

#include "model/OverlayBase.h"
#include "model/PageListener.h"
#include "model/PageRef.h"  // for PageRef
#include "model/Text.h"
#include "util/Color.h"  // for Color
#include "util/Range.h"
#include "util/raii/GObjectSPtr.h"
#include "util/raii/GSourceURef.h"

#include "TextSession.h"

class XojFont;
class Control;
class TextEditorCallbacks;
struct KeyEvent;
class FlyingClickableIcon;
class TextAlignment;

namespace xoj::util {
template <class T>
class DispatchPool;
template <class T>
struct Point;
};  // namespace xoj::util

namespace xoj::view {
class TextEditionView;
};

class TextEditor: public OverlayBase, public PageListener {
public:
    TextEditor(Control* control, const PageRef& page, GtkWidget* xournalWidget, double x, double y);
    virtual ~TextEditor();

    /** Represents the different kinds of text selection */
    enum class SelectType { WORD, PARAGRAPH, ALL };

    bool onKeyPressEvent(const KeyEvent& event);
    bool onKeyReleaseEvent(const KeyEvent& event);
    void mousePressed(double x, double y);  ///< Coordinates are in Page coordinates
    void mouseMoved(double x, double y);    ///< Coordinates are in Page coordinates
    void mouseReleased();

    bool isEventInEditor(double x, double y) const;  ///< Coordinates are in Page coordinates

    /**
     * @brief Returns a pointer to the edited Text element.
     * Warning: The content of the Text element does not need to be up to date with the buffer's content
     */
    Text* getTextElement() const;

    bool bufferEmpty() const;

    void setFont(XojFont font);
    void setColor(Color color);
    void setAlignment(TextAlignment al);
    void setJustify(bool justify);
    void setFollowPage(bool enabled);
    void setFlowAroundDrawings(bool enabled);
    void pageChanged() override;
    void rectChanged(xoj::util::Rectangle<double>&) override { pageChanged(); }
    void rangeChanged(Range&) override { pageChanged(); }
    void elementChanged(const Element*) override { pageChanged(); }
    void elementsChanged(const std::vector<const Element*>&, const Range&) override { pageChanged(); }
    const TextLayout& getTextLayout() const { return session->getLayout(); }
    PangoLayout* getUpToDateLayout() const { return session->getPangoLayout(); }
    const TextSession& getSession() const { return *session; }

    const std::shared_ptr<xoj::util::DispatchPool<xoj::view::TextEditionView>>& getViewPool() const;

    Color getSelectionColor() const;

    const Range& getCursorBox() const;
    inline const Range& getContentBoundingBox() const { return previousBoundingBox; }
    inline const Text::Boxes& getBoxes() const { return boxes; }
    inline double getCurrentWrapWidth() const { return session->getWrapWidth(); }

    bool isCursorVisible() const;

    void deleteFromCursor(GtkDeleteType type, int count);
    void copyToClipboard() const;
    void cutToClipboard();
    void pasteFromClipboard();
    void selectAtCursor(TextEditor::SelectType ty);

    void onViewCreation() const;  ///< Call upon creation of a view

private:
    void toggleOverwrite();
    void toggleBoldFace();
    void increaseFontSize();
    void decreaseFontSize();
    void moveCursor(GtkMovementStep step, int count, bool extendSelection);
    void backspace();
    void linebreak();
    void tabulation();

    void afterFontChange();
    void replaceBufferContent(const std::string& text);

    void finalizeEdition();
    void initializeEditionAt(double x, double y);

private:
    void updateBoxes();
    void repaintEditor(bool sizeChanged = true);

    void repaintCursorAfterChange();
    void resetImContext();

    static void bufferPasteDoneCallback(GtkTextBuffer* buffer, GtkClipboard* clipboard, TextEditor* te);

    static void iMCommitCallback(GtkIMContext* context, const gchar* str, TextEditor* te);
    static void iMPreeditChangedCallback(GtkIMContext* context, TextEditor* te);
    static bool iMRetrieveSurroundingCallback(GtkIMContext* context, TextEditor* te);
    static bool imDeleteSurroundingCallback(GtkIMContext* context, gint offset, gint n_chars, TextEditor* te);

    void moveCursorIterator(const GtkTextIter* newLocation, gboolean extendSelection);

    void jumpALine(GtkTextIter* textIter, int count);

    void markPos(double x, double y, bool extendSelection);  ///< Coordinates are in Page coordinates

    void contentsChanged(bool forceCreateUndoAction = false);
    void updateCursorBox();
    void updateDraggableIcons() const;  ///< Update the position of the handles

    /// Tell the session what the buffer contains, or only where its cursor and selection are
    void passOnContent();
    void passOnCursor();

    static void blinkCallback(TextEditor* te);

private:
    Control* control;
    PageRef page;

    /**
     * @brief Pointer to the main window's widget. Used for fetching settings and clipboards, and ringing the bell.
     */
    GtkWidget* xournalWidget;

    std::unique_ptr<TextSession> session;  ///< The edited text, as last passed on from the buffer

    xoj::util::GObjectSPtr<GtkIMContext> imContext;
    xoj::util::GObjectSPtr<GtkTextBuffer> buffer;

    /**
     * @brief Tracks the bounding box of the editor from the last render.
     *
     * Because adding or deleting lines may cause the size of the bounding box to change,
     * we need to repaint the union of the current and previous bboxes.
     */
    Range previousBoundingBox;

    /// @brief Tracks the Pango boxes of the editor from the last render.
    Text::Boxes boxes;

    Range cursorBox;  ///< in Text coordinates

    std::shared_ptr<xoj::util::DispatchPool<xoj::view::TextEditionView>> viewPool;

    std::unique_ptr<FlyingClickableIcon> moveIcon;
    std::unique_ptr<FlyingClickableIcon> extendIcon;

    // cursor blinking timings. In millisecond.
    unsigned int cursorBlinkingTimeOn = 0;
    unsigned int cursorBlinkingTimeOff = 0;
    xoj::util::GSourceURef blinkTimer;
    bool cursorBlink = true;

    bool needImReset = false;
    bool mouseDown = false;
    bool cursorOverwrite = false;
    bool cursorVisible = false;

    // In a blinking period, how much time is the cursor visible vs not visible
    static constexpr unsigned int CURSOR_ON_MULTIPLIER = 2;
    static constexpr unsigned int CURSOR_OFF_MULTIPLIER = 1;
    static constexpr unsigned int CURSOR_DIVIDER = CURSOR_ON_MULTIPLIER + CURSOR_OFF_MULTIPLIER;

    struct KeyBindings;
    static const KeyBindings keyBindings;
};
