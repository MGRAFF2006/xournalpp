#include "SaveHandler.h"

#include <optional>  // for optional
#include <algorithm>  // for any_of
#include <cstring>  // for memcmp
#include <array>      // for array
#include <fstream>    // for ifstream, ofstream
#include <cinttypes>   // for PRIx32
#include <cstdint>     // for uint32_t
#include <cstdio>      // for sprintf, size_t

#include <cairo.h>                  // for cairo_surface_t
#include <gdk-pixbuf/gdk-pixbuf.h>  // for gdk_pixbuf_save
#include <glib.h>                   // for g_free, g_strdup_printf

#include "control/pagetype/PageTypeHandler.h"  // for PageTypeHandler
#include "control/xml/XmlImageNode.h"          // for XmlImageNode
#include "control/xml/XmlNode.h"               // for XmlNode
#include "control/xml/XmlPointNode.h"          // for XmlPointNode
#include "control/xml/XmlTexNode.h"            // for XmlTexNode
#include "control/xml/XmlTextNode.h"           // for XmlTextNode
#include "control/xojfile/XmlAttrs.h"          // for xml_attrs
#include "control/xojfile/XmlTags.h"           // for xml_tags
#include "control/xojfile/XmlValues.h"         // for xml_values
#include "model/AudioContent.h"                // for AudioContent
#include "model/BackgroundImage.h"             // for BackgroundImage
#include "model/Document.h"                    // for Document
#include "model/Element.h"                     // for Element, ELEMENT_IMAGE
#include "model/Font.h"                        // for XojFont
#include "model/Image.h"                       // for Image
#include "model/Layer.h"                       // for Layer
#include "model/LineStyle.h"                   // for LineStyle
#include "model/Link.h"                        // for Link
#include "model/PageType.h"                    // for PageType
#include "model/Point.h"                       // for Point
#include "model/Stroke.h"                      // for Stroke, StrokeCapStyle
#include "model/StrokeStyle.h"                 // for StrokeStyle
#include "model/TexImage.h"                    // for TexImage
#include "model/Text.h"                        // for Text
#include "model/XojPage.h"                     // for XojPage
#include "pdf/base/XojPdfDocument.h"           // for XojPdfDocument
#include "util/raii/GObjectSPtr.h"
#include "util/OutputStream.h"                 // for GzOutputStream, Output...
#include "util/PathUtil.h"                     // for clearExtensions, normalizeAssetPath
#include "util/PlaceholderString.h"            // for PlaceholderString
#include "util/i18n.h"                         // for FS, _F

#include "config.h"  // for FILE_FORMAT_VERSION
#include "filesystem.h"


static constexpr auto& TAG_NAMES = xoj::xml_tags::NAMES;
using TagType = xoj::xml_tags::Type;

SaveHandler::SaveHandler(Purpose purpose): purpose(purpose) {
    this->firstPdfPageVisited = false;
    this->attachBgId = 1;
}

SaveHandler::~SaveHandler() = default;

void SaveHandler::prepareSave(const Document* doc, const fs::path& path) {
    // What lies beside the note belongs beside the real file. But recovery files, and notes that were no links when we
    // opened or saved them, became links by another program that saves space. What they lead to belongs to others
    this->target = purpose != NOTE || doc->isKnown(path) ? path : Util::resolveLinks(path);
    if (target.filename().string().ends_with(".autosave.xopp")) {
        this->target = path;  // Also made by such a program. Recovery files are deleted some time
    }
    this->expected = purpose == NOTE ? doc->getKnownHash(target) : std::string();
    this->saved.clear();
    this->presentPdf.clear();
    this->presentImages.clear();
    this->pdf = doc->getPdfDocument().getContent();
    this->keptFiles.clear();
    this->recoveredFrom = purpose != NOTE && !doc->getFilepath().empty() ?
                                  Util::resolveLinks(doc->getFilepath()) += ".bg.pdf" :
                                  fs::path();
    if (this->root) {
        // cleanup old data
        backgroundImages.clear();
    }

    this->firstPdfPageVisited = false;
    this->attachBgId = 1;
    this->attachments.clear();

    root.reset(new XmlNode(TAG_NAMES[TagType::XOURNAL]));

    this->needsCurrentFileVersion = false;
    writeHeader();

    auto preview = doc->getPreview();
    if (preview) {
        auto* image = new XmlImageNode(TAG_NAMES[TagType::PREVIEW]);
        image->setImage(preview.get());
        this->root->addChild(image);
    }

    for (size_t i = 0; i < doc->getPageCount(); i++) {
        PageRef p = doc->getPage(i);
        p->getBackgroundImage().clearSaveState();
    }

    for (size_t i = 0; i < doc->getPageCount(); i++) {
        PageRef p = doc->getPage(i);
        visitPage(root.get(), p, doc, static_cast<int>(i), target);
    }
    writeFileVersion();
}

void SaveHandler::writeHeader() {
    this->root->setAttrib(xoj::xml_attrs::CREATOR_STR, PROJECT_STRING);
    // Reserves the attribute's place. writeFileVersion() sets the final value.
    this->root->setAttrib(xoj::xml_attrs::FILEVERSION_STR, FILE_FORMAT_VERSION);
    this->root->addChild(new XmlTextNode(TAG_NAMES[TagType::TITLE],
                                         std::string{"Xournal++ document - see "} + PROJECT_HOMEPAGE_URL));
}

void SaveHandler::writeFileVersion() {
    // Released versions (<= 1.3) warn about version 5. Only claim it if the document contains something they misread.
    constexpr int LAST_RELEASED_FILE_FORMAT_VERSION = 4;
    this->root->setAttrib(xoj::xml_attrs::FILEVERSION_STR,
                          this->needsCurrentFileVersion ? FILE_FORMAT_VERSION : LAST_RELEASED_FILE_FORMAT_VERSION);
}

auto SaveHandler::getColorStr(Color c, unsigned char alpha) -> std::string {
    char str[10];
    sprintf(str, "#%08" PRIx32, uint32_t(c) << 8U | alpha);
    std::string color(str);
    return color;
}

void SaveHandler::writeAudio(XmlNode* node, const AudioContent& audio) {
    if (!audio.getAudioFilename().empty()) {
        /** set stroke timestamp value to the XmlPointNode */
        node->setAttrib(xoj::xml_attrs::TIMESTAMP_STR, audio.getTimestamp());
        auto audioFilename = audio.getAudioFilename().generic_u8string();
        node->setAttrib(xoj::xml_attrs::AUDIO_FILENAME_STR, audioFilename);
    }
}

void SaveHandler::visitStroke(XmlPointNode* stroke, const Stroke* s) {
    StrokeTool t = s->getToolType();

    unsigned char alpha = 0xff;

    if (t >= StrokeTool::NAMES.size()) {
        g_warning("Unknown StrokeTool::Value: %d", static_cast<unsigned int>(t));
        t = StrokeTool::PEN;
    }

    stroke->setAttrib(xoj::xml_attrs::TOOL_STR, StrokeTool::NAMES[t]);

    if (t == StrokeTool::PEN) {
        writeAudio(stroke, *s);
    } else if (t == StrokeTool::HIGHLIGHTER) {
        alpha = 0x7f;
    }

    stroke->setAttrib(xoj::xml_attrs::COLOR_STR, getColorStr(s->getColor(), alpha).c_str());

    const auto& pts = s->getPointVector();

    stroke->setPoints(pts);

    if (s->hasPressure()) {
        std::vector<double> values;
        values.reserve(pts.size() + 1);
        values.emplace_back(s->getWidth());
        std::transform(pts.begin(), pts.end() - 1, std::back_inserter(values), [](const Point& p) { return p.z; });
        stroke->setAttrib(xoj::xml_attrs::WIDTH_STR, std::move(values));
    } else {
        stroke->setAttrib(xoj::xml_attrs::WIDTH_STR, s->getWidth());
    }

    visitStrokeExtended(stroke, s);
}

/**
 * Export the fill attributes
 */
void SaveHandler::visitStrokeExtended(XmlPointNode* stroke, const Stroke* s) {
    if (s->getFill() != -1) {
        stroke->setAttrib(xoj::xml_attrs::FILL_STR, s->getFill());
    }

    StrokeCapStyle capStyle = s->getStrokeCapStyle();

    if (capStyle >= StrokeCapStyle::NAMES.size()) {
        g_warning("Unknown stroke cap type: %d", static_cast<int>(capStyle));
        capStyle = StrokeCapStyle::ROUND;
    }

    stroke->setAttrib(xoj::xml_attrs::CAPSTYLE_STR, StrokeCapStyle::NAMES[capStyle]);

    if (s->getLineStyle().hasDashes()) {
        stroke->setAttrib(xoj::xml_attrs::STYLE_STR, StrokeStyle::formatStyle(s->getLineStyle()));
    }
}

static inline std::vector<double> makeMatrixVector(const RectangularElement& e) {
    const auto& m = e.getTransformation();
    return std::vector<double>{m.xx, m.yx, m.xy, m.yy, m.shift.x, m.shift.y};
}

static inline bool nearEnough(double a, double b) { return std::abs(a - b) < 1e-8; };

static inline bool isMatrixHomogeneousScaling(const RectangularElement& e) {
    const auto& m = e.getTransformation();
    return nearEnough(m.yx, 0.) && nearEnough(m.xy, 0.) && nearEnough(m.xx, m.yy) && m.xx > 0.;
}

static inline bool isMatrixPositiveScaling(const RectangularElement& e) {
    const auto& m = e.getTransformation();
    return nearEnough(m.yx, 0.) && nearEnough(m.xy, 0.) && m.xx > 0. && m.yy > 0.;
}

static bool isBmp(const Image& i) {
    const auto* data = i.getRawData();
    return i.getRawDataLength() >= 2 && data[0] == 'B' && data[1] == 'M';
}

void SaveHandler::visitImage(XmlImageNode* image, const Image* i) {
    if (i->hasData() && !isBmp(*i)) {
        image->setImageData(std::string(i->getBinaryData()));
    } else {
        image->setImage(i->getImage());
    }
}

void SaveHandler::visitText(XmlNode* layer, const Text& t, const XojPage& p) {
    if (t.getText().empty()) {
        g_warning("Trying to save an empty Text element. Discarding it!");
        return;
    }
    auto* text = new XmlTextNode(TAG_NAMES[TagType::TEXT], t.getText());
    layer->addChild(text);

    const XojFont& f = t.getFont();

    text->setAttrib(xoj::xml_attrs::FONT_STR, f.getName().c_str());
    const bool pageLayout = t.getFollowPage() || t.getFlowAroundDrawings();
    if (pageLayout || !isMatrixHomogeneousScaling(t) || t.getWrap() != Text::NO_WRAP ||
        t.getAlign() != TextAlignment::LEFT || t.getJustify()) {
        this->needsCurrentFileVersion = true;
    }
    // The size may only take over the scale if there is no width that would have to follow
    const bool scaledWidth = t.getWrap() != Text::NO_WRAP && t.getTransformation().xx != 1.;
    if (isMatrixHomogeneousScaling(t) && !pageLayout && !scaledWidth) {
        // Save as file version 4 for backward compatibility
        text->setAttrib(xoj::xml_attrs::SIZE_STR, t.getTransformation().xx * f.getSize());
        const auto& origin = t.getTransformation().shift;
        text->setAttrib(xoj::xml_attrs::X_COORD_STR, origin.x);
        text->setAttrib(xoj::xml_attrs::Y_COORD_STR, origin.y);
    } else {
        text->setAttrib(xoj::xml_attrs::SIZE_STR, f.getSize());
        text->setAttrib(xoj::xml_attrs::MATRIX_STR, makeMatrixVector(t));
        // Released versions refuse a text without these. We ignore them, as there is a matrix.
        const auto origin = t.getVisibleOrigin(p);
        text->setAttrib(xoj::xml_attrs::X_COORD_STR, origin.x);
        text->setAttrib(xoj::xml_attrs::Y_COORD_STR, origin.y);
    }
    text->setAttrib(xoj::xml_attrs::COLOR_STR, getColorStr(t.getColor()).c_str());
    if (t.getFollowPage())
        text->setAttrib(xoj::xml_attrs::FOLLOW_PAGE_STR, xoj::xml_values::TRUE_STR);
    if (t.getFlowAroundDrawings())
        text->setAttrib(xoj::xml_attrs::FLOW_DRAWINGS_STR, xoj::xml_values::TRUE_STR);
    if (auto w = t.getWrap(); w != Text::NO_WRAP) {
        text->setAttrib(xoj::xml_attrs::WRAP_STR, w);
    }
    if (auto al = t.getAlign(); al != TextAlignment::LEFT) {
        text->setAttrib(xoj::xml_attrs::ALIGN_STR, TextAlignment::NAMES[al]);
    }
    if (t.getJustify()) {
        text->setAttrib(xoj::xml_attrs::JUSTIFY_STR, xoj::xml_values::TRUE_STR);
    }

    writeAudio(text, t);
}

void SaveHandler::visitLayer(XmlNode* page, const Layer* l, const XojPage& p) {
    auto* layer = new XmlNode(TAG_NAMES[TagType::LAYER]);
    page->addChild(layer);
    if (l->hasName()) {
        layer->setAttrib(xoj::xml_attrs::NAME_STR, l->getName().c_str());
    }

    bool isTypedTextInLayer = false;
    for (const auto& e: l->getElementsView()) {
        if (e->getType() == ELEMENT_STROKE) {
            auto* s = dynamic_cast<const Stroke*>(e);
            auto* stroke = new XmlPointNode(TAG_NAMES[TagType::STROKE]);
            layer->addChild(stroke);
            visitStroke(stroke, s);
        } else if (e->getType() == ELEMENT_TEXT) {
            const auto* t = dynamic_cast<const Text*>(e);
            isTypedTextInLayer |= t == typed.edited;
            if (typed.text && t == typed.original) {
                t = typed.text.get();
                if (t->getText().empty()) {
                    continue;  // It is going to be removed
                }
            }
            visitText(layer, *t, p);
        } else if (e->getType() == ELEMENT_IMAGE) {
            auto* i = dynamic_cast<const Image*>(e);
            auto* image = new XmlImageNode(TAG_NAMES[TagType::IMAGE]);
            layer->addChild(image);

            visitImage(image, i);
            // Released versions refuse a picture without these. Newer ones ignore them if there is a matrix.
            const Range r(i->getBoundingBox());
            image->setAttrib(xoj::xml_attrs::LEFT_POS_STR, r.minX);
            image->setAttrib(xoj::xml_attrs::TOP_POS_STR, r.minY);
            image->setAttrib(xoj::xml_attrs::RIGHT_POS_STR, r.maxX);
            image->setAttrib(xoj::xml_attrs::BOTTOM_POS_STR, r.maxY);
            if (isMatrixPositiveScaling(*i)) {
                // Add metadata to allow for lazy loading
                const auto& s = i->getNaturalSize();
                image->setAttrib(xoj::xml_attrs::NATURAL_SIZE_STR, std::vector<double>{s.width, s.height});
            } else {
                this->needsCurrentFileVersion = true;
                image->setAttrib(xoj::xml_attrs::MATRIX_STR, makeMatrixVector(*i));
            }
        } else if (e->getType() == ELEMENT_TEXIMAGE) {
            auto* i = dynamic_cast<const TexImage*>(e);
            auto* image = new XmlTexNode(TAG_NAMES[TagType::TEXIMAGE], std::string(i->getBinaryData()));
            layer->addChild(image);

            image->setAttrib(xoj::xml_attrs::TEXT_STR, i->getText().c_str());
            // Released versions refuse a picture without these. Newer ones ignore them if there is a matrix.
            const Range r(i->getBoundingBox());
            image->setAttrib(xoj::xml_attrs::LEFT_POS_STR, r.minX);
            image->setAttrib(xoj::xml_attrs::TOP_POS_STR, r.minY);
            image->setAttrib(xoj::xml_attrs::RIGHT_POS_STR, r.maxX);
            image->setAttrib(xoj::xml_attrs::BOTTOM_POS_STR, r.maxY);
            if (isMatrixPositiveScaling(*i)) {
                // Add metadata to allow for lazy loading
                const auto& s = i->getNaturalSize();
                image->setAttrib(xoj::xml_attrs::NATURAL_SIZE_STR, std::vector<double>{s.width, s.height});
            } else {
                this->needsCurrentFileVersion = true;
                image->setAttrib(xoj::xml_attrs::MATRIX_STR, makeMatrixVector(*i));
            }
        } else if (e->getType() == ELEMENT_LINK) {
            this->needsCurrentFileVersion = true;
            auto* l = dynamic_cast<const Link*>(e);
            auto* link = new XmlTextNode(TAG_NAMES[TagType::LINK], l->getText());
            layer->addChild(link);

            const XojFont& f = l->getFont();

            link->setAttrib(xoj::xml_attrs::ALIGN_STR, TextAlignment::NAMES[l->getAlignment()]);
            link->setAttrib(xoj::xml_attrs::FONT_STR, f.getName().c_str());
            link->setAttrib(xoj::xml_attrs::SIZE_STR, f.getSize());
            link->setAttrib(xoj::xml_attrs::MATRIX_STR, makeMatrixVector(*l));
            link->setAttrib(xoj::xml_attrs::COLOR_STR, getColorStr(l->getColor()).c_str());
            link->setAttrib(xoj::xml_attrs::URL_STR, l->getUrl().c_str());
        }
    }
    if (typed.text && !typed.original && typed.layer == l && !isTypedTextInLayer) {
        visitText(layer, *typed.text, p);
    }
}

void SaveHandler::addError(std::string message) {
    if (!this->errorMessage.empty()) {
        this->errorMessage += "\n";
    }
    this->errorMessage += std::move(message);
}

static bool hasContent(const fs::path& file, const std::string& content) {
    std::error_code failed;
    if (fs::file_size(file, failed) != content.size() || failed) {
        return false;
    }
    std::ifstream in(file, std::ios::binary);
    std::array<char, 65536> part{};
    size_t done = 0;
    while (in.read(part.data(), part.size()) || in.gcount() > 0) {
        const auto length = static_cast<size_t>(in.gcount());
        if (content.compare(done, length, part.data(), length) != 0) {
            return false;
        }
        done += length;
    }
    return done == content.size();
}

bool SaveHandler::stagePdf(const Document& doc, const fs::path& filepath) {
    this->attachments.push_back(filepath);
    const auto content = doc.getPdfDocument().getContent();
    try {
        const auto present = fs::symlink_status(filepath);
        if (!content) {
            // The PDF is missing. One that lies there belongs to another note, unless it is this one and is damaged
            std::error_code ignored;
            if (fs::is_symlink(present) ||
                (fs::is_regular_file(present) && !fs::equivalent(filepath, doc.getPdfFilepath(), ignored))) {
                files.setAside(filepath);
            }
            return true;
        }
        if (fs::is_regular_file(present) && hasContent(filepath, *content)) {
            this->presentPdf = filepath;
            return true;
        }
        // Another PDF beside a note is never lost, no matter how it came there
        const auto written = files.add(filepath, /*keepOld=*/purpose == NOTE);
        if (!recoveredFrom.empty() && hasContent(recoveredFrom, *content)) {
            // Some file systems copy without using space
            std::error_code failed;
            fs::copy_file(recoveredFrom, written, failed);
            if (!failed && hasContent(written, *content)) {
                return true;
            }
        }
        std::ofstream out(written, std::ios::binary);
        out.write(content->data(), static_cast<std::streamsize>(content->size()));
        out.close();
        if (!out) {
            throw fs::filesystem_error("The file is incomplete. Is the disk full?", filepath,
                                       std::make_error_code(std::errc::io_error));
        }
    } catch (const fs::filesystem_error& e) {
        if (purpose != NOTE) {
            files.discard();
            attachments.clear();
            if (!recoveredFrom.empty() && hasContent(recoveredFrom, *content)) {
                return false;  // The note's own one does it as well
            }
            if (purpose == EMERGENCY) {
                // Better the notes without their PDF than nothing. It counts as missing, and no old one is taken for it
                std::error_code failed;
                if (fs::exists(fs::symlink_status(filepath, failed))) {
                    files.setAside(filepath);
                }
                return true;
            }
        }
        addError(FS(_F("Could not write background \"{1}\", {2}") % filepath.u8string() % e.what()));
    }
    return true;
}

void SaveHandler::visitPage(XmlNode* root, ConstPageRef p, const Document* doc, int id, const fs::path& target) {
    auto* page = new XmlNode(TAG_NAMES[TagType::PAGE]);
    root->addChild(page);
    page->setAttrib(xoj::xml_attrs::WIDTH_STR, p->getWidth());
    page->setAttrib(xoj::xml_attrs::HEIGHT_STR, p->getHeight());

    auto* background = new XmlNode(TAG_NAMES[TagType::BACKGROUND]);
    page->addChild(background);

    writeBackgroundName(background, p);

    using xoj::xml_attrs::BackgroundType;
    using xoj::xml_attrs::Domain;

    if (p->getBackgroundType().isPdfPage()) {
        /**
         * ATTENTION! The original xournal can only read the XML if the attributes are in the right order!
         * DO NOT CHANGE THE ORDER OF THE ATTRIBUTES!
         */

        background->setAttrib(xoj::xml_attrs::TYPE_STR, BackgroundType::NAMES[BackgroundType::PDF]);
        if (!firstPdfPageVisited) {
            firstPdfPageVisited = true;

            // For recovery, the path has to do if the PDF is missing
            const bool isMissing = !doc->getPdfDocument().getContent();
            const bool attach = doc->isAttachPdf() && (purpose == NOTE || !isMissing);
            const bool isAttached = attach && stagePdf(*doc, fs::path(target) += ".bg.pdf");
            const fs::path pdf = attach && !isAttached ? recoveredFrom : doc->getPdfFilepath();
            if (isAttached) {
                background->setAttrib(xoj::xml_attrs::DOMAIN_STR, Domain::NAMES[Domain::ATTACH]);
                background->setAttrib(xoj::xml_attrs::FILENAME_STR, "bg.pdf");
            } else {
                // "absolute" just means path. For backward compatibility, it is hard to change the word
                background->setAttrib(xoj::xml_attrs::DOMAIN_STR, Domain::NAMES[Domain::ABSOLUTE]);
                auto normalizedPath = Util::normalizeAssetPath(pdf, target.parent_path(),
                                                               doc->getPathStorageMode());
                background->setAttrib(xoj::xml_attrs::FILENAME_STR, normalizedPath.c_str());
            }
        }
        background->setAttrib(xoj::xml_attrs::PAGE_NUMBER_STR, p->getPdfPageNr() + 1);
    } else if (p->getBackgroundType().isImagePage()) {
        background->setAttrib(xoj::xml_attrs::TYPE_STR, BackgroundType::NAMES[BackgroundType::PIXMAP]);

        int cloneId = p->getBackgroundImage().getCloneId();
        if (cloneId != -1) {
            background->setAttrib(xoj::xml_attrs::DOMAIN_STR, Domain::NAMES[Domain::CLONE]);
            char* filename = g_strdup_printf("%i", cloneId);
            background->setAttrib(xoj::xml_attrs::FILENAME_STR, filename);
            g_free(filename);
        } else if (p->getBackgroundImage().isAttached() && p->getBackgroundImage().getPixbuf()) {
            char* filename = g_strdup_printf("bg_%d.png", this->attachBgId++);
            background->setAttrib(xoj::xml_attrs::DOMAIN_STR, Domain::NAMES[Domain::ATTACH]);
            background->setAttrib(xoj::xml_attrs::FILENAME_STR, filename);

            // Store the changed info to update the document in updateDocumentInfo()
            backgroundImages.emplace_back(ImageInfo{p->getBackgroundImage(), fs::path(filename), id});
            g_free(filename);
        } else {
            // "absolute" just means path. For backward compatibility, it is hard to change the word
            background->setAttrib(xoj::xml_attrs::DOMAIN_STR, Domain::NAMES[Domain::ABSOLUTE]);
            auto normalizedPath = Util::normalizeAssetPath(p->getBackgroundImage().getFilepath(), target.parent_path(),
                                                           doc->getPathStorageMode());
            background->setAttrib(xoj::xml_attrs::FILENAME_STR, normalizedPath.c_str());

            // Store the changed info to update the document in updateDocumentInfo()
            backgroundImages.emplace_back(ImageInfo{p->getBackgroundImage(), std::nullopt, id});
        }
    } else {
        writeSolidBackground(background, p);
    }

    // no layer, but we need to write one layer, else the old Xournal cannot read the file
    if (p->getLayerCount() == 0) {
        auto* layer = new XmlNode(TAG_NAMES[TagType::LAYER]);
        page->addChild(layer);
    }

    for (const Layer* l: p->getLayersView()) {
        visitLayer(page, l, *p);
    }
}

void SaveHandler::writeSolidBackground(XmlNode* background, ConstPageRef p) {
    using xoj::xml_attrs::BackgroundType;
    background->setAttrib(xoj::xml_attrs::TYPE_STR, BackgroundType::NAMES[BackgroundType::SOLID]);
    background->setAttrib(xoj::xml_attrs::COLOR_STR, getColorStr(p->getBackgroundColor()));
    background->setAttrib(xoj::xml_attrs::STYLE_STR,
                          PageTypeHandler::getStringForPageTypeFormat(p->getBackgroundType().format));

    // Not compatible with Xournal, so the background needs
    // to be changed to a basic one!
    if (!p->getBackgroundType().config.empty()) {
        background->setAttrib(xoj::xml_attrs::CONFIG_STR, p->getBackgroundType().config);
    }
}

void SaveHandler::writeBackgroundName(XmlNode* background, ConstPageRef p) {
    if (p->backgroundHasName()) {
        background->setAttrib(xoj::xml_attrs::NAME_STR, p->getBackgroundName());
    }
}

void SaveHandler::saveTo(const fs::path& path, ProgressListener* listener) {
    write(path, listener);
    commit();
}

void SaveHandler::write(const fs::path& /*the one from prepareSave()*/, ProgressListener* listener) {
    if (!this->errorMessage.empty()) {
        return;  // Without its PDF, the note must not replace the one before
    }
    try {
        writeImages(target);
        // The note comes last, so that it is there at any time
        const fs::path note = files.add(target);
        GzOutputStream out(note);
        if (out.getLastError().empty()) {
            saveTo(&out, listener);
            out.close();
        }
        if (!out.getLastError().empty()) {
            addError(out.getLastError());
        } else {
            this->saved = Util::contentHash(note);
            files.flush();
        }
    } catch (const fs::filesystem_error& e) {
        addError(e.what());
    }
}

/// What follows the name of `start` in the name of `file`. Whether case matters is up to the file system.
static std::optional<std::string> restOfName(const fs::path& file, const fs::path& start) {
    const auto name = file.filename().string();
    const auto length = start.filename().string().size();
    if (name.size() < length) {
        return std::nullopt;
    }
    auto rest = name.substr(length);
    std::error_code differs;
    const bool isSame = name.starts_with(start.filename().string()) ||
                        fs::equivalent(file, fs::path(start) += rest, differs);
    return isSame ? std::optional(std::move(rest)) : std::nullopt;
}

/// The note as it is on disk now gets another name, with what belongs to it
static fs::path keepVersion(const fs::path& note) {
    const auto folder = note.parent_path();
    const auto stem = note.stem().string();
    fs::path kept;
    // Nothing that belongs to an earlier one may be there either
    const auto isTaken = [&](const fs::path& name) {
        return std::any_of(fs::directory_iterator(folder), fs::directory_iterator(), [&](const auto& file) {
            return restOfName(file.path(), name).has_value();
        });
    };
    for (int i = 1; kept.empty() || fs::exists(fs::symlink_status(kept)) || isTaken(kept); ++i) {
        kept = folder / (stem + " (other version" + (i > 1 ? " " + std::to_string(i) : "") + ")" + note.extension().string());
    }
    FileReplacement files;
    for (const auto& file: fs::directory_iterator(folder)) {
        const auto rest = restOfName(file.path(), note);
        if (rest && rest->starts_with(".bg") && !rest->ends_with("~") && file.is_regular_file()) {
            fs::copy_file(file.path(), files.add(fs::path(kept) += *rest, /*keepOld=*/true));
        }
    }
    fs::copy_file(note, files.add(kept));
    files.commit();
    return kept;
}

void SaveHandler::commit() {
    try {
        if (this->errorMessage.empty()) {
            if (!presentPdf.empty() && !hasContent(presentPdf, *pdf)) {
                throw fs::filesystem_error("The PDF was changed while saving. Please save again.", presentPdf,
                                           std::make_error_code(std::errc::io_error));
            }
            for (const auto& [image, hash]: presentImages) {
                if (Util::contentHash(image) != hash) {
                    throw fs::filesystem_error("The picture was changed while saving. Please save again.", image,
                                               std::make_error_code(std::errc::io_error));
                }
            }
            std::error_code failed;
            if (!expected.empty() && fs::exists(target, failed) && Util::contentHash(target) != expected) {
                keptFiles.push_back(keepVersion(target));
            }
            if (purpose != NOTE) {
                for (const auto& file: attachments) {
                    FileReplacement::releaseLinks(file);
                }
                FileReplacement::releaseLinks(target);
            }
            files.commit();
        }
    } catch (const fs::filesystem_error& e) {
        addError(e.what());
    }
    keptFiles.insert(keptFiles.end(), files.getKept().begin(), files.getKept().end());
    files.discard();
}

void SaveHandler::saveTo(OutputStream* out, ProgressListener* listener) {
    out->write("<?xml version=\"1.0\" standalone=\"no\"?>\n");
    root->writeOut(out, listener);
}

static bool showsSame(const fs::path& file, const GdkPixbuf* image) {
    std::error_code ignored;
    if (!fs::is_regular_file(fs::symlink_status(file, ignored))) {
        return false;
    }
    const xoj::util::GObjectSPtr<GdkPixbuf> present(gdk_pixbuf_new_from_file(Util::toGFilename(file).c_str(), nullptr),
                                                    xoj::util::adopt);
    return present && gdk_pixbuf_get_byte_length(present.get()) == gdk_pixbuf_get_byte_length(image) &&
           gdk_pixbuf_get_width(present.get()) == gdk_pixbuf_get_width(image) &&
           gdk_pixbuf_get_n_channels(present.get()) == gdk_pixbuf_get_n_channels(image) &&
           gdk_pixbuf_get_rowstride(present.get()) == gdk_pixbuf_get_rowstride(image) &&
           std::memcmp(gdk_pixbuf_read_pixels(present.get()), gdk_pixbuf_read_pixels(image),
                       gdk_pixbuf_get_byte_length(image)) == 0;
}

void SaveHandler::writeImages(const fs::path& filepath) {
    for (const auto& info: backgroundImages) {
        if (!info.newPath) {
            continue;
        }
        const auto image = (fs::path(filepath) += ".") += info.newPath.value();
        attachments.push_back(image);
        const auto hash = Util::contentHash(image);
        if (!hash.empty() && showsSame(image, info.image.getPixbuf())) {
            presentImages.emplace_back(image, hash);
            continue;
        }
        GError* error = nullptr;
        // Are we certain that does not modify the GdkPixbuf?
        if (!gdk_pixbuf_save(const_cast<GdkPixbuf*>(info.image.getPixbuf()), Util::toGFilename(files.add(image, /*keepOld=*/purpose == NOTE)).c_str(),
                             "png", &error, nullptr)) {
            addError(FS(_F("Could not write background \"{1}\", {2}") % image.u8string() %
                        (error ? error->message : "")));
            g_clear_error(&error);
        }
    }
}

void SaveHandler::updateDocumentInfo(Document* doc) {
    // Even after an error at the very end, the note can be in place
    if (purpose == NOTE && !saved.empty() && (errorMessage.empty() || Util::contentHash(target) == saved)) {
        doc->setKnownContent(target, saved);
    }
    for (auto& info: backgroundImages) {
        if (info.newPath) {
            info.image.setFilepath(std::move(info.newPath.value()));
        }
        info.image.setCloneId(info.newId);
    }
    backgroundImages.clear();
    if (purpose == NOTE && errorMessage.empty()) {
        doc->rememberFiles();
    }
}


auto SaveHandler::getErrorMessage() -> const std::string& { return this->errorMessage; }
