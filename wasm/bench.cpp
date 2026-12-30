/*
 * Opens, draws, edits and saves a file through the core and prints how long each step takes.
 * Built natively and as WebAssembly, so that both numbers come from the same steps.
 *
 *   core-bench FILE.xopp [pixels per unit] [pages] [output prefix]
 *
 * @license GNU GPLv2 or later
 */
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include <cairo.h>

#include "core.h"

using Clock = std::chrono::steady_clock;

template <typename F>
static double ms(F&& f) {
    const auto start = Clock::now();
    f();
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

template <typename F>
static double median(int runs, F&& f) {
    std::vector<double> t;
    for (int i = 0; i < runs; ++i) {
        t.push_back(ms(f));
    }
    std::sort(t.begin(), t.end());
    return t[t.size() / 2];
}

static bool writePng(std::vector<uint8_t> px, int w, int h, const std::string& path) {
    for (size_t i = 0; i < px.size(); i += 4) {
        std::swap(px[i], px[i + 2]);
    }
    auto* s = cairo_image_surface_create_for_data(px.data(), CAIRO_FORMAT_ARGB32, w, h, 4 * w);
    const bool ok = cairo_surface_write_to_png(s, path.c_str()) == CAIRO_STATUS_SUCCESS;
    cairo_surface_destroy(s);
    return ok;
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s FILE.xopp [pixels per unit] [pages] [output prefix]\n", argv[0]);
        return 2;
    }
    const double scale = argc > 2 ? std::atof(argv[2]) : 2;
    const int limit = argc > 3 ? std::atoi(argv[3]) : 3;
    const std::string out = argc > 4 ? argv[4] : "";

    int pages = 0;
    std::printf("open %.1f ms\n", ms([&] { pages = core_open(argv[1]); }));
    if (pages < 0) {
        std::fprintf(stderr, "%s\n", core_error());
        return 1;
    }
    for (int p = 0; p < std::min(pages, limit); ++p) {
        const int w = static_cast<int>(std::ceil(core_page_width(p) * scale));
        const int h = static_cast<int>(std::ceil(core_page_height(p) * scale));
        std::vector<uint8_t> px(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
        const double first = ms([&] { core_render(p, scale, 0, 0, w, h, px.data()); });
        const double again = median(5, [&] { core_render(p, scale, 0, 0, w, h, px.data()); });
        // The area a finished stroke or an eraser step touches
        std::vector<uint8_t> part(256 * 256 * 4);
        const double tile = median(9, [&] { core_render(p, scale, w / 2, h / 2, 256, 256, part.data()); });
        std::printf("page %d: %d elements, %dx%d, first %.1f ms, again %.1f ms, 256x256 part %.1f ms\n", p + 1,
                    core_page_elements(p), w, h, first, again, tile);
        if (!out.empty() && !writePng(px, w, h, out + "-" + std::to_string(p + 1) + ".png")) {
            return 1;
        }
    }

    const int before = core_page_elements(0);
    std::vector<double> pts;
    for (int i = 0; i < 40; ++i) {
        pts.insert(pts.end(), {60. + 8 * i, 100. + 3 * i, 1. + .5 * std::sin(i)});
    }
    std::printf("add stroke %.2f ms\n", ms([&] { core_add_stroke(0, pts.data(), 40, 0x3333cc, 1.41, CORE_PEN, 0); }));
    const bool added = core_page_elements(0) == before + 1;
    std::vector<double> steps;
    for (int i = 0; i < 40; ++i) {
        steps.push_back(ms([&] { core_erase(0, 200, 60 + 3 * i, 5, 0); }));
    }
    core_erase_end();
    std::sort(steps.begin(), steps.end());
    std::printf("eraser step median %.2f ms, longest %.2f ms\n", steps[steps.size() / 2], steps.back());
    const int cut = core_page_elements(0);
    std::printf("undo %.2f ms\n", ms([&] { core_undo(); }));
    const bool undone = core_page_elements(0) == before + 1;
    core_redo();
    const bool redone = core_page_elements(0) == cut;

    const std::string copy = out.empty() ? "core-bench.xopp" : out + ".xopp";
    int failed = 0;
    std::printf("save %.1f ms\n", ms([&] { failed = core_save(copy.c_str()); }));
    const bool same = !failed && core_open(copy.c_str()) == pages && core_page_elements(0) == cut;
    std::printf("elements: %d before, %d after erasing, %d in the saved copy. added %d, undone %d, redone %d, saved %d\n",
                before, cut, core_page_elements(0), added, undone, redone, !failed);
    const bool ok = added && cut != before + 1 && undone && redone && same;
    std::printf("edit, undo, redo, save and reopen: %s\n", ok ? "ok" : "FAILED");
    return ok ? 0 : 1;
}
