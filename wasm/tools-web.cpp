// The small browser module of tools.h. GLib is only there for warnings, so its headers are enough.
#include <cstdarg>
#include <cstdio>

#include <glib.h>

extern "C" void g_log(const char*, GLogLevelFlags, const char* format, ...) {
    va_list args;
    va_start(args, format);
    std::vfprintf(stderr, format, args);
    va_end(args);
}
