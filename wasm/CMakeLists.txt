# The document core of Xournal++ without GTK, as a native benchmark and as WebAssembly. See README.md.
cmake_minimum_required(VERSION 3.20)
project(xournalpp-core LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if (NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif ()

set(root ${CMAKE_CURRENT_SOURCE_DIR}/..)
file(STRINGS core-sources.txt sources)
list(TRANSFORM sources PREPEND ${root}/)

# What the main build's configure step would write
set(PROJECT_NAME xournalpp-core)
set(PROJECT_VERSION 1.4.0+core)
set(PROJECT_HOMEPAGE_URL https://github.com/xournalpp/xournalpp)
set(APP_ID ${PROJECT_NAME})
set(APP_FOLDER ${PROJECT_NAME})
set(APP_TITLE ${PROJECT_NAME})
set(DEV_FILE_FORMAT_VERSION 5)
# As in the desktop application. Needs libstdc++ 11 or LLVM's libc++ 20. In the browser, g_ascii_strtod is far slower,
# because the C library there computes with software floating point numbers of 128 bits.
set(ENABLE_FLOAT_FROM_CHARS 1)
foreach (name config config-debug config-dev config-features config-git)
    configure_file(${root}/src/${name}.h.in generated/${name}.h ESCAPE_QUOTES @ONLY)
endforeach ()

find_package(PkgConfig REQUIRED)
pkg_check_modules(DEPS REQUIRED glib-2.0 gio-2.0 cairo pangocairo gdk-pixbuf-2.0 poppler-glib libzip zlib)

add_library(core STATIC ${sources} core.cpp shim/shim.cpp)
# The stand-ins come first, so that they win over the headers of the desktop application
target_include_directories(core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/shim ${CMAKE_CURRENT_BINARY_DIR}/generated ${root}/src
        ${root}/src/core ${root}/src/util/include ${root}/src/util ${DEPS_INCLUDE_DIRS})
target_compile_options(core PUBLIC -Wno-deprecated-declarations "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/shim/std.h")

# What follows the pen without delay, see tools.h
set(tools tools.cpp ${root}/src/core/control/tools/GuidedLine.cpp ${root}/src/core/control/tools/ShapePoints.cpp ${root}/src/core/control/tools/StrokeBuilder.cpp ${root}/src/core/control/tools/StrokeStabilizer.cpp
        ${root}/src/core/model/SplineSegment.cpp ${root}/src/core/model/Snapping.cpp)

if (EMSCRIPTEN)
    list(APPEND tools ${root}/src/core/model/Point.cpp ${root}/src/core/model/MathVect.cpp ${root}/src/util/Range.cpp)
    # One index in Layer.cpp narrows where long has 32 bits
    target_compile_options(core PUBLIC -pthread -fwasm-exceptions -msimd128 -Wno-c++11-narrowing)
    # Everything that core.h declares
    file(STRINGS core.h exports REGEX "core_[a-z0-9_]+\\(.*;")
    list(TRANSFORM exports REPLACE "^.*[ *](core_[a-z0-9_]+)\\(.*$" "_\\1")
    list(JOIN exports "," exports)
    add_executable(xournalpp-core web.cpp)
    target_link_libraries(xournalpp-core core ${DEPS_STATIC_LDFLAGS})
    # GLib, pango and others call functions through mismatching types, which WebAssembly only allows with this
    # emulation. It costs some speed and size. Correcting those calls would be the better way.
    target_link_options(xournalpp-core PRIVATE -sEMULATE_FUNCTION_POINTER_CASTS=1 -sBINARYEN_EXTRA_PASSES=--pass-arg=max-func-params@32
            ${CORE_LINK_FLAGS} -pthread -fwasm-exceptions -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=64MB
            -sSTACK_SIZE=1MB -sDEFAULT_PTHREAD_STACK_SIZE=512KB "-sPTHREAD_POOL_SIZE=Math.max(2,Math.min(6,navigator.hardwareConcurrency))" "--embed-file=${FONT_DIR}@/usr/share/fonts"
            "--embed-file=${CMAKE_CURRENT_SOURCE_DIR}/fonts.conf@${FONT_CONFIG}" -sMODULARIZE=1 -sEXPORT_ES6=1 -sENVIRONMENT=web,worker
            -sINCOMING_MODULE_JS_API=wasmMemory,locateFile,onAbort
            "-sEXPORTED_FUNCTIONS=_malloc,_free,${exports}" -sEXPORTED_RUNTIME_METHODS=FS,ccall,UTF8ToString)

    file(STRINGS tools.h exports REGEX "tools_[a-z0-9_]+\\(.*;")
    list(TRANSFORM exports REPLACE "^.*[ *](tools_[a-z0-9_]+)\\(.*$" "_\\1")
    list(JOIN exports "," exports)
    add_executable(xournalpp-tools tools-web.cpp ${tools})
    target_include_directories(xournalpp-tools PRIVATE $<TARGET_PROPERTY:core,INTERFACE_INCLUDE_DIRECTORIES>)
    target_compile_options(xournalpp-tools PRIVATE "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/shim/std.h" -ffunction-sections)
    target_link_options(xournalpp-tools PRIVATE --no-entry -sMODULARIZE=1 -sEXPORT_ES6=1 -sENVIRONMENT=web -sFILESYSTEM=0
            -sALLOW_MEMORY_GROWTH=1 -sINITIAL_MEMORY=1MB -sSTACK_SIZE=64KB "-sEXPORTED_FUNCTIONS=${exports}"
            -sEXPORTED_RUNTIME_METHODS=HEAPF64)
else ()
    add_executable(core-bench bench.cpp)
    target_link_libraries(core-bench core ${DEPS_LDFLAGS})
    add_executable(core-test test.cpp ${tools})
    target_link_libraries(core-test core ${DEPS_LDFLAGS})
endif ()
