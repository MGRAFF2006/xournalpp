/*
 * Xournal++
 *
 * Error handler, prints a stacktrace if Xournal++ crashes
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include "filesystem.h"  // for path

class Document;
class TextSession;
void setEmergencyDocument(const Document* doc);
/// The text that is being edited, or null
void setEmergencyTyping(const TextSession* session);
void installCrashHandlers();
void emergencySave();
/// Gives a file from emergencySave() that could only be read in part a folder of its own, so that it stays.
/// Returns where it is now. Throws fs::filesystem_error.
fs::path keepDamagedRecovery(const fs::path& file);
