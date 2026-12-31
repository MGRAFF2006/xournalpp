#include "CrashHandler.h"

#include <atomic>
#include <csignal>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <glib.h>

#include "control/tools/TextSession.h"    // for TextSession
#include "control/xojfile/SaveHandler.h"  // for SaveHandler
#include "util/PathUtil.h"
#include "util/Util.h"  // for getPid
#include "util/Stacktrace.h"
#include "util/VersionInfo.h"
#include "util/raii/CStringWrapper.h"  // for OwnedCString

#include "filesystem.h"  // for path

static std::atomic<const Document*> document = nullptr;
static std::atomic<const TextSession*> typing = nullptr;
static std::atomic<int> alreadyCrashed = 0;

extern "C" void forceClose(int sig) {
    g_warning("Force close requested with signal %i", sig);
    emergencySave();
    exit(1);
}

void setEmergencyDocument(const Document* doc) { document = doc; }
void setEmergencyTyping(const TextSession* session) { typing = session; }

void emergencySave() {
    if (document == nullptr) {
        return;
    }

    std::cerr << "Trying to emergency save the current open document..." << std::endl;

    auto const& filepath = Util::getConfigFile("emergencysave-" + std::to_string(Util::getPid()) + ".xopp");

    const auto save = [&](TypedText typed) {
        SaveHandler handler(SaveHandler::EMERGENCY);
        handler.setTypedText(std::move(typed));
        handler.prepareSave(document, filepath);
        handler.saveTo(filepath);

        if (!handler.getErrorMessage().empty()) {
            std::cerr << "Error: " << handler.getErrorMessage() << std::endl;
        } else {
            std::cerr << "Successfully saved document to \"" << char_cast(filepath.u8string()) << "\"" << std::endl;
        }
    };
    save({});
    // In a second step, as the text can be what the crash is about
    if (const TextSession* session = typing) {
        if (auto typed = session->getTypedText(); typed.text) {
            save(std::move(typed));
        }
    }
}

fs::path keepDamagedRecovery(const fs::path& file) {
    const auto folder = file.parent_path();
    const auto name = file.filename().string();
    const std::unique_ptr<GDateTime, decltype(&g_date_time_unref)> now(g_date_time_new_now_local(), g_date_time_unref);
    const auto time = xoj::util::OwnedCString::assumeOwnership(g_date_time_format(now.get(), "%Y-%m-%d %H.%M.%S"));
    const auto kept = std::string("Damaged recovery file ") + time.get() + ".xopp";
    std::vector<fs::path> parts;
    for (const auto& entry: fs::directory_iterator(folder)) {
        if (entry.path().filename().string().starts_with(name + ".")) {
            parts.push_back(entry.path());
        }
    }
    parts.push_back(file);  // Last, as it is found again if anything fails before
    for (const auto& part: parts) {
        fs::rename(part, folder / (kept + part.filename().string().substr(name.size())));
    }
    return folder / kept;
}


/// Print a backtrace and try to make an emergency save
extern "C" void crashHandler(int sig) {
    int crash = ++alreadyCrashed;

    std::cerr << "\n\n\n*************************************************************************\n\n";
    std::cerr << "[Crash Handler] Crashed " << crash << " time(s) with signal " << sig << std::endl;
    if (crash == 1) {  // Avoid a loop in case we crash again on emergencySave()
        std::cerr << xoj::util::getVersionInfo() << std::endl;

        std::cerr << "\nTry to get a stacktrace...\n";

        Stacktrace::printStacktrace(std::cerr);
        std::cerr << std::endl;

        emergencySave();
    }

#ifdef __unix__
    // Forward the signal for the system's default handling - we may get a coredump
    std::signal(sig, SIG_DFL);
    kill(getpid(), sig);
#endif

    exit(crash);
}

void installCrashHandlers() {
    std::signal(SIGTERM, forceClose);
    std::signal(SIGINT, forceClose);
    std::signal(SIGSEGV, crashHandler);
    std::signal(SIGFPE, crashHandler);
    std::signal(SIGILL, crashHandler);
    std::signal(SIGABRT, crashHandler);
#ifdef SIGTRAP
    std::signal(SIGTRAP, crashHandler);
#endif
}
