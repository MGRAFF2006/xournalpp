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

class SaveHandler {
public:
    /// forRecovery: the saved file only matters after a crash, so it may refer to files elsewhere
    explicit SaveHandler(bool forRecovery = false);
    virtual ~SaveHandler();

public:
    /// Whether released versions (<= 1.3) show the prepared document with mistakes, and warn about it
    bool isForNewerVersions() const { return needsCurrentFileVersion; }
    /// The files that belong to the saved one and lie beside it: pictures and the PDF behind the pages
    const std::vector<fs::path>& getAttachments() const { return attachments; }
    /// Prepare an XML tree corresponding to the document - Needs read-only access to the Document
    void prepareSave(const Document* doc, const fs::path& target);
    /// Writes the XML to the given path. Does not access the Document instance
    void saveTo(const fs::path& filepath, ProgressListener* listener = nullptr);
    /**
     * Writes the XML to the given stream. Does not access the Document instance with the following exception:
     * attached background images are written to disk. This is safe as long as we do not modify the background images
     * anywhere
     */
    void saveTo(OutputStream* out, const fs::path& filepath, ProgressListener* listener = nullptr);
    /// Update document information. Requires write access to the Document.
    void updateDocumentInfo(Document* doc);

    const std::string& getErrorMessage();

protected:
    static std::string getColorStr(Color c, unsigned char alpha = 0xff);

    virtual void visitPage(XmlNode* root, ConstPageRef p, const Document* doc, int id, const fs::path& target);
    virtual void visitLayer(XmlNode* page, const Layer* l, const XojPage& p);
    virtual void visitImage(XmlImageNode* image, const Image* i);
    virtual void visitStroke(XmlPointNode* stroke, const Stroke* s);

    /**
     * Export the fill attributes
     */
    virtual void visitStrokeExtended(XmlPointNode* stroke, const Stroke* s);

    void addError(std::string message);
    void stagePdf(const Document& doc, const fs::path& filepath);
    /// Puts the PDF in its place, or removes it after an error
    void publishPdf();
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
    bool forRecovery;
    fs::path pdfFilepath;  ///< Where a new attached PDF belongs
    std::optional<fs::path> stagedPdf;  ///< and where it waits until the note itself is written
};
