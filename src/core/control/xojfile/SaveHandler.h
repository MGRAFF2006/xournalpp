/*
 * Xournal++
 *
 * Saves a document
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <memory>  // for unique_ptr
#include <optional>
#include <string>  // for string
#include <vector>  // for vector

#include "control/xml/XmlNode.h"    // for XmlNode
#include "model/BackgroundImage.h"  // for BackgroundImage
#include "model/PageRef.h"          // for PageRef
#include "util/Color.h"             // for Color

#include "model/TypedText.h"  // for TypedText
#include "util/FileReplacement.h"

#include "filesystem.h"  // for path

class XmlPointNode;
class XmlImageNode;
class ProgressListener;
class AudioContent;
class Document;
class Image;
class Layer;
class OutputStream;
class Stroke;
class Text;

class SaveHandler {
public:
    /// EMERGENCY saves the notes even if their PDF cannot be saved with them
    enum Purpose { NOTE, AUTOSAVE, EMERGENCY };
    explicit SaveHandler(Purpose purpose = NOTE);
    virtual ~SaveHandler();

public:
    /// Whether released versions (<= 1.3) show the prepared document with mistakes, and warn about it
    bool isForNewerVersions() const { return needsCurrentFileVersion; }
    /// The files that belong to the saved one and lie beside it: pictures and the PDF behind the pages
    const std::vector<fs::path>& getAttachments() const { return attachments; }
    /// Where the files are now that others had put in place of ours
    const std::vector<fs::path>& getKeptFiles() const { return keptFiles; }
    /// For recovery files, to call before prepareSave(): what is being typed counts as part of the document
    void setTypedText(TypedText text) { typed = std::move(text); }
    /// Prepare an XML tree corresponding to the document - Needs read-only access to the Document
    void prepareSave(const Document* doc, const fs::path& target);
    /**
     * Writes the XML to the given path, together with what lies beside it. Does not access the Document instance with
     * the exception of attached background images. This is safe as long as we do not modify them anywhere.
     * After an error, the files that were there before are unchanged.
     */
    void saveTo(const fs::path& filepath, ProgressListener* listener = nullptr);
    /// The two halves of saveTo(): everything is written beside the old files, and then takes their places.
    /// Without commit(), the old files stay.
    void write(const fs::path& filepath, ProgressListener* listener = nullptr);
    void commit();
    /// Writes only the XML
    void saveTo(OutputStream* out, ProgressListener* listener = nullptr);
    /// Update document information. Requires write access to the Document.
    void updateDocumentInfo(Document* doc);

    const std::string& getErrorMessage();

protected:
    static std::string getColorStr(Color c, unsigned char alpha = 0xff);

    virtual void visitPage(XmlNode* root, ConstPageRef p, const Document* doc, int id, const fs::path& target);
    virtual void visitLayer(XmlNode* page, const Layer* l, const XojPage& p);
    void visitText(XmlNode* layer, const Text& t, const XojPage& p);
    virtual void visitImage(XmlImageNode* image, const Image* i);
    virtual void visitStroke(XmlPointNode* stroke, const Stroke* s);

    /**
     * Export the fill attributes
     */
    virtual void visitStrokeExtended(XmlPointNode* stroke, const Stroke* s);

    void addError(std::string message);
    /// Returns false if the note has to refer to the PDF elsewhere, see recoveredFrom
    bool stagePdf(const Document& doc, const fs::path& filepath);
    void writeImages(const fs::path& filepath);
    virtual void writeHeader();
    /// Called once all pages are visited
    virtual void writeFileVersion();
    virtual void writeSolidBackground(XmlNode* background, ConstPageRef p);
    virtual void writeAudio(XmlNode* node, const AudioContent& audio);
    virtual void writeBackgroundName(XmlNode* background, ConstPageRef p);

protected:
    std::unique_ptr<XmlNode> root{};
    bool firstPdfPageVisited;
    int attachBgId;
    bool needsCurrentFileVersion = false;  ///< The document contains something released versions misread

    std::string errorMessage;

    struct ImageInfo {
        BackgroundImage image;  ///< This is a wrapped shared pointer
        std::optional<fs::path> newPath;
        int newId;
    };
    std::vector<ImageInfo> backgroundImages{};
    std::vector<fs::path> attachments;
    TypedText typed;
    Purpose purpose;
    fs::path target;           ///< The real file
    std::string expected;      ///< Hash of the note's file as we know it, or empty
    std::string saved;         ///< and of the new one
    fs::path presentPdf;       ///< Was right already and has to be so at the end
    std::vector<std::pair<fs::path, std::string>> presentImages;  ///< The same for pictures, with their hash
    std::shared_ptr<const std::string> pdf;
    std::vector<fs::path> keptFiles;
    fs::path recoveredFrom;    ///< The attached PDF of the note, when saving for recovery
    FileReplacement files;
};
