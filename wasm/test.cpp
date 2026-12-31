/*
 * Tests the C interface of the core: core-test FOLDER-WITH-TEST-FILES PDF
 *
 * @license GNU GPLv2 or later
 */
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "core.h"
#include "tools.h"

static int failures = 0;
#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            std::printf("FAILED line %d: %s\n", __LINE__, #condition); \
            ++failures;                                                         \
        }                                                                       \
    } while (0)

struct Area {
    double x = 0, y = 0, w = 0, h = 0;
};
static Area selection() {
    Area a;
    core_selection_area(&a.x);
    return a;
}
static bool near(double a, double b) { return std::abs(a - b) < 0.01; }
static bool same(const Area& a, const Area& b) {
    return near(a.x, b.x) && near(a.y, b.y) && near(a.w, b.w) && near(a.h, b.h);
}
static std::vector<uint8_t> picture(int page) {
    const int w = static_cast<int>(core_page_width(page)), h = static_cast<int>(core_page_height(page));
    std::vector<uint8_t> px(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
    CHECK(core_render(page, 1, 0, 0, w, h, px.data()) == 0);
    return px;
}
/// Draws only what was reported as changed into an old picture. The result has to be the new one.
static void expectChangesReported(std::vector<uint8_t> before, int page) {
    const int w = static_cast<int>(core_page_width(page)), h = static_cast<int>(core_page_height(page));
    int p;
    Area a;
    while (core_take_change(&p, &a.x)) {
        CHECK(p == page);
        const int x = std::max(0, static_cast<int>(std::floor(a.x - 2))), y = std::max(0, static_cast<int>(std::floor(a.y - 2)));
        const int right = std::min(w, static_cast<int>(std::ceil(a.x + a.w + 2)));
        const int bottom = std::min(h, static_cast<int>(std::ceil(a.y + a.h + 2)));
        if (right <= x || bottom <= y) {
            continue;
        }
        std::vector<uint8_t> part(static_cast<size_t>(right - x) * static_cast<size_t>(bottom - y) * 4);
        CHECK(core_render(p, 1, x, y, right - x, bottom - y, part.data()) == 0);
        for (int row = 0; row < bottom - y; ++row) {
            std::copy_n(part.begin() + row * (right - x) * 4, (right - x) * 4, before.begin() + ((y + row) * w + x) * 4);
        }
    }
    // Cairo rounds the edges of letters differently in a part of a page. Nobody can see that.
    const auto now = picture(page);
    int most = 0;
    for (size_t i = 0; i < now.size(); ++i) {
        most = std::max(most, std::abs(before[i] - now[i]));
    }
    CHECK(most < 8);
}
static void forgetChanges();
static void expectSame(const std::vector<uint8_t>& picture) {
    forgetChanges();
    expectChangesReported(picture, 0);
}
static void forgetChanges() {
    int p;
    Area a;
    while (core_take_change(&p, &a.x)) {}
}
static void line(double x1, double y1, double x2, double y2, int tool = CORE_PEN) {
    std::vector<double> p;
    for (int i = 0; i <= 20; ++i) {
        p.insert(p.end(), {x1 + (x2 - x1) * i / 20, y1 + (y2 - y1) * i / 20, tool == CORE_PEN ? 1 + i % 3 : 0.});
    }
    CHECK(core_add_stroke(0, p.data(), 21, 0x3333cc, 1.41, tool, 0) == 0);
}

/// Draws a shaky line from (0, 0) to (100, 0) and returns how much its height varies and where it ends
static std::pair<double, double> shaky(int smooth, double amount, int steady) {
    tools_line_begin(smooth, amount, steady, 1, 2, 0, 0, 1, 0);
    for (int i = 1; i <= 100; ++i) {
        const int before = tools_line_count(), changed = tools_line_move(i, i == 100 ? 0 : i % 2 ? 1 : -1, 1, 8 * i);
        CHECK(changed <= before && changed <= tools_line_count());
    }
    tools_line_end();
    const double* points = tools_line_points();
    const int count = tools_line_count();
    double height = 0;
    for (int i = 1; i < count; ++i) {
        height += std::abs(points[3 * i + 1] - points[3 * i - 2]);
        CHECK(points[3 * i + 2] > 1.5 && points[3 * i + 2] < 2.5);
    }
    return {height, points[3 * count - 3]};
}

static void expectSmoothLines() {
    const auto [drawn, end] = shaky(0, 1, 0);
    CHECK(drawn > 190 && end == 100);
    for (const auto& [smooth, amount, steady]:
         {std::tuple{1, 20., 0}, {2, .5, 0}, {0, 1., 1}, {0, 1., 2}, {1, 20., 1}, {2, .5, 2}}) {
        const auto [height, last] = shaky(smooth, amount, steady);
        CHECK(height < .8 * drawn);
        CHECK(std::abs(last - 100) < .5);
    }
    // Without pressure, and a dot
    tools_line_begin(1, 20, 0, 1, 2, 5, 5, -1, 0);
    tools_line_move(50, 5, -1, 8);
    CHECK(tools_line_points()[2] < 0 && tools_line_count() > 1);
    tools_line_begin(1, 20, 0, 1, 2, 5, 5, .5, 0);
    tools_line_end();
    CHECK(tools_line_count() >= 1 && tools_line_points()[0] == 5);
}

static void expectShapes() {
    const auto place = [](int i) { return std::pair(tools_line_points()[3 * i], tools_line_points()[3 * i + 1]); };
    const auto last = [&] { return place(tools_line_count() - 1); };
    tools_shape(TOOLS_LINE, 10, 10, 60, 11, 2, 0, 0);  // almost level
    CHECK(tools_line_count() == 2 && std::abs(last().second - 10) < 1e-9 && last().first > 59);
    tools_shape(TOOLS_ARROW, 10, 10, 110, 10, 2, 0, 0);
    CHECK(tools_line_count() == 6 && last().first == 110 && place(2).first < 100);
    tools_shape(TOOLS_DOUBLE_ARROW, 10, 10, 110, 10, 2, 0, 0);
    CHECK(tools_line_count() == 10);
    tools_shape(TOOLS_RECTANGLE, 10, 10, 60, 30, 2, 1, 0);
    CHECK(tools_line_count() == 5 && place(2) == std::pair(60., 60.) && last() == place(0));
    tools_shape(TOOLS_ELLIPSE, 50, 50, 70, 60, 2, 0, 1);
    CHECK(tools_line_count() > 40 && place(0) == std::pair(70., 50.) && last() == place(0));
    // A curve from one place up and down to another, and a corner between straight lines
    tools_curve_begin();
    tools_curve_knot(0, 0, 0, -40);
    tools_curve_knot(100, 0, 0, 40);
    tools_curve_end();
    double top = 0;
    for (int i = 0; i < tools_line_count(); ++i) {
        top = std::min(top, place(i).second);
    }
    CHECK(tools_line_count() > 8 && std::abs(top + 30) < 1 && last() == std::pair(100., 0.));
    tools_curve_begin();
    for (const auto& [x, y]: {std::pair(0., 0.), {50., 0.}, {50., 50.}}) {
        tools_curve_knot(x, y, 0, 0);
    }
    tools_curve_end();
    CHECK(place(0) == std::pair(0., 0.) && last() == std::pair(50., 50.));
    // Along the long side of a setsquare that is turned by a right angle: straight, however shaky the pen is
    const double cm = 28.34;
    CHECK(tools_guide_begin(0, 300, 300, 1.5707963267948966, 8, 298, 250) == 1);
    tools_guide_move(290, 200);
    tools_guide_move(299, 350);
    CHECK(tools_line_count() == 2 && std::abs(place(0).first - 300) < 1e-6 && std::abs(last().first - 300) < 1e-6);
    CHECK(std::abs(place(0).second - 200) < 1e-6 && std::abs(last().second - 350) < 1e-6);
    // From its middle through the angle scale. Its body is below the origin here
    CHECK(tools_guide_begin(0, 300, 300, 0, 8, 300 + 3.9 * cm, 300 + 3.9 * cm) == 1);
    tools_guide_move(300 + cm, 300 + 2 * cm);  // Within the scale, the angle stays
    CHECK(place(0) == std::pair(300., 300.) && std::abs(last().first - last().second) < 1e-6);
    CHECK(tools_guide_begin(0, 300, 300, 0, 8, 300, 300 + 2 * cm) == 0 && tools_guide_begin(0, 300, 300, 0, 8, 300, 250) == 0);
    // Around the compass, more than once, and along its radius
    CHECK(tools_guide_begin(1, 300, 300, 0, 3, 300 + 2.8 * cm, 300) == 1);
    for (int i = 1; i <= 80; ++i) {
        tools_guide_move(300 + 90 * std::cos(i / 10.), 300 + 90 * std::sin(i / 10.));
    }
    for (int i = 0; i < tools_line_count(); ++i) {
        CHECK(std::abs(std::hypot(place(i).first - 300, place(i).second - 300) - 3 * cm) < 1e-6);
    }
    CHECK(tools_line_count() == 101 && std::hypot(place(0).first - last().first, place(0).second - last().second) < 1e-6);
    CHECK(tools_guide_begin(1, 300, 300, 0, 3, 330, 302) == 1 && tools_guide_begin(1, 300, 300, 0, 3, 270, 330) == 0);
    tools_shape(TOOLS_AXES, 50, 50, 90, 10, 2, 0, 1);
    CHECK(tools_line_count() == 3 && place(1) == std::pair(50., 50.) && tools_line_points()[2] < 0);
}

int main(int argc, char** argv) {
    expectSmoothLines();
    expectShapes();
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    if (argc < 3) {
        return 2;
    }
    const std::string files = argv[1], pdf = argv[2];
    const auto temp = std::filesystem::temp_directory_path() / "xournalpp-core-test";
    std::filesystem::remove_all(temp);
    std::filesystem::create_directories(temp);

    CHECK(core_open((temp / "missing.xopp").c_str()) == -1);
    CHECK(std::string(core_error()) != "");

    // Selecting, changing and undoing on a file with text, pictures and ink
    CHECK(core_open((files + "/packaged_xopp/suite.xopp").c_str()) > 0);
    forgetChanges();
    const int original = core_page_elements(0);
    auto before = picture(0);
    line(300, 300, 380, 340);
    expectChangesReported(before, 0);
    CHECK(core_page_elements(0) == original + 1);

    CHECK(core_select_at(0, 340, 320, 4) == 1);
    CHECK(core_selection_only_ink());
    const Area at = selection();
    CHECK(core_select_at(0, 340, 420, 1) == 0 || !same(selection(), at));

    const double box[] = {290, 290, 390, 350};
    CHECK(core_select(0, box, 2, 1) == 1);
    CHECK(same(selection(), at));
    const double lasso[] = {280, 280, 400, 280, 400, 360, 280, 360, 280, 281};
    CHECK(core_select(0, lasso, 5, 0) == 1);
    CHECK(same(selection(), at));

    before = picture(0);
    core_selection_lift();
    expectChangesReported(before, 0);
    CHECK(core_page_elements(0) == original);
    core_selection_drop(1, 1, 50, 20, 0);
    CHECK(core_page_elements(0) == original + 1);
    CHECK(same(selection(), {at.x + 50, at.y + 20, at.w, at.h}));
    core_selection_lift();
    core_selection_drop(1, 1, 0, 0, 0);  // put down where it was
    CHECK(same(selection(), {at.x + 50, at.y + 20, at.w, at.h}));
    core_undo();
    CHECK(core_select(0, box, 2, 1) == 1 && same(selection(), at));

    // Twice as large, with the upper left corner of the frame where it is
    core_selection_drop(2, 2, at.x * (1 - 2), at.y * (1 - 2), 0);
    Area large = selection();
    CHECK(near(large.x, at.x) && near(large.y, at.y) && std::abs(large.w - 2 * at.w) < 6);
    before = picture(0);
    core_undo();
    expectChangesReported(before, 0);
    CHECK(core_select(0, box, 2, 1) == 1 && std::abs(selection().w - at.w) < 0.5);

    core_selection_drop(1, 1, 0, 0, M_PI / 2);
    CHECK(near(selection().x + selection().w / 2, at.x + at.w / 2) && std::abs(selection().w - at.h) < 1);
    core_undo();

    CHECK(core_select(0, box, 2, 1) == 1);
    before = picture(0);
    core_selection_color(0xff0000);
    expectChangesReported(before, 0);
    core_selection_duplicate(30, 30);
    CHECK(core_page_elements(0) == original + 2 && same(selection(), {at.x + 30, at.y + 30, at.w, at.h}));
    core_selection_delete();
    CHECK(core_page_elements(0) == original + 1 && core_selected() == 0);
    core_undo();
    core_undo();
    core_undo();
    CHECK(core_page_elements(0) == original + 1);

    // Everything at once, also text and pictures
    CHECK(core_select_all(0) > 0);
    before = picture(0);
    core_selection_drop(1, 1, 10, 10, 0);
    CHECK(before != picture(0));
    forgetChanges();
    core_undo();
    CHECK(before == picture(0));

    // The eraser reports what it touches
    before = picture(0);
    forgetChanges();
    for (int i = 0; i < 12; ++i) {
        core_erase(0, 340, 290 + 5 * i, 4, 0);
    }
    core_erase_end();
    expectChangesReported(before, 0);
    CHECK(core_page_elements(0) >= original + 2);  // it may also cut what was there before
    before = picture(0);
    core_undo();
    expectChangesReported(before, 0);
    while (core_can_undo()) {
        core_undo();
    }
    CHECK(core_page_elements(0) == original && core_can_redo());

    // A selection that is being dragged is part of the saved file
    line(300, 300, 380, 340);
    CHECK(core_select_at(0, 340, 320, 4) == 1);
    core_selection_lift();
    CHECK(core_save_copy((temp / "lifted.xopp").c_str()) == 0);
    CHECK(core_open((temp / "lifted.xopp").c_str()) > 0 && core_page_elements(0) == original + 1);

    // Typing
    CHECK(core_open((files + "/packaged_xopp/suite.xopp").c_str()) > 0);
    forgetChanges();
    before = picture(0);
    CHECK(core_text_begin(0, 300, 500, 0x3333cc, "Sans", 12) == 2 && core_text_page() == 0);
    expectChangesReported(before, 0);
    before = picture(0);
    core_text_set("Grüße\nzweite Zeile", 7, 7);
    expectChangesReported(before, 0);
    int lines[2];
    core_text_lines(lines);
    CHECK(lines[0] == -1 && lines[1] > 8);
    core_text_cursor(lines[1], lines[1]);
    core_text_lines(lines);
    CHECK(lines[0] == 7 && lines[1] == -1);
    core_text_cursor(7, 7);
    Area frame[2];
    core_text_areas(&frame[0].x);
    CHECK(frame[0].w > 50 && frame[1].h > 5 && core_text_find(frame[1].x, frame[1].y + frame[1].h / 2) == 7);
    before = picture(0);
    core_text_cursor(7, 0);
    expectChangesReported(before, 0);
    core_text_cursor(0, 0);
    before = picture(0);
    core_text_style(0xff0000, 20, core_text_flow());
    CHECK(core_text_color() == 0xff0000 && core_text_size() == 20);
    expectChangesReported(before, 0);
    const auto typed = picture(0);
    // Saved in the middle of typing, which goes on
    CHECK(core_save((temp / "typing.xopp").c_str()) == 0 && core_page_elements(0) == original && core_text_page() == 0);
    expectSame(typed);
    core_text_end();
    CHECK(core_text_page() == -1 && core_page_elements(0) == original + 1);
    forgetChanges();
    expectSame(typed);
    core_text_areas(&frame[0].x);
    CHECK(core_text_begin(0, frame[0].x + 5, frame[0].y + 5, 0, "Sans", 12) == 1);
    CHECK(std::string(core_text_content()) == "Grüße\nzweite Zeile");
    core_text_end();
    core_undo();  // the unchanged text cannot be undone, but its creation
    CHECK(core_page_elements(0) == original);
    core_redo();
    CHECK(core_text_begin(0, frame[0].x + 5, frame[0].y + 5, 0, "Sans", 12) == 1);
    core_text_set("", 0, 0);
    CHECK(core_save((temp / "empty.xopp").c_str()) == 0);
    core_text_end();
    CHECK(core_page_elements(0) == original);
    core_undo();
    expectSame(typed);
    CHECK(core_open((temp / "typing.xopp").c_str()) > 0 && core_page_elements(0) == original + 1 && typed == picture(0));

    // A clean shape
    CHECK(core_open((files + "/packaged_xopp/suite.xopp").c_str()) > 0);
    std::vector<double> square;
    const double corners[][2] = {{100, 100}, {201, 99}, {200, 202}, {99, 200}, {100, 101}};
    for (int c = 0; c < 4; ++c) {
        for (int i = 0; i < 20; ++i) {
            square.insert(square.end(), {corners[c][0] + (corners[c + 1][0] - corners[c][0]) * i / 20,
                                         corners[c][1] + (corners[c + 1][1] - corners[c][1]) * i / 20, 0});
        }
    }
    CHECK(core_add_stroke(0, square.data(), 80, 0, 1.41, CORE_PEN, 1) == 0 && core_recognized());

    // Pages
    CHECK(core_open((files + "/packaged_xopp/pages.xopp").c_str()) > 2);
    {
        const int count = core_page_count(), version = core_pages_version();
        const auto ids = [] {
            std::vector<int> res;
            for (int i = 0; i < core_page_count(); ++i) {
                res.push_back(core_page_id(i));
            }
            return res;
        };
        const auto start = ids();
        const auto first = picture(0), second = picture(1);
        CHECK(core_page_move(0, 1) == 0 && core_page_id(1) == start[0] && core_page_id(0) == start[1]);
        CHECK(picture(1) == first && picture(0) == second && core_pages_version() > version);
        line(20, 20, 60, 60);  // on what was the second page
        CHECK(core_page_duplicate(0) == 0 && core_page_count() == count + 1 && picture(0) == picture(1));
        CHECK(core_page_add(count + 1) == 0 && core_page_elements(count + 1) == 0);
        CHECK(core_page_width(count + 1) == core_page_width(count));
        CHECK(core_page_delete(0) == 0 && core_page_count() == count + 1);
        CHECK(core_save((temp / "pages.xopp").c_str()) == 0);
        const auto last = ids();
        for (int i = 0; i < 5; ++i) {
            core_undo();
        }
        CHECK(!core_can_undo() && core_page_count() == count && picture(0) == first && picture(1) == second);
        for (int i = 0; i < 5; ++i) {
            core_redo();
        }
        CHECK(core_page_count() == count + 1 && core_page_id(1) == last[1]);
        const auto changed = picture(0);
        CHECK(core_open((temp / "pages.xopp").c_str()) == count + 1 && picture(0) == changed);
        while (core_page_count() > 1) {
            CHECK(core_page_delete(0) == 0);
        }
        CHECK(core_page_delete(0) == 1 && core_page_move(0, 1) == 1 && core_page_add(5) == 1);
    }

    // A PDF to write on, saved as one file that opens again on its own
    const int pages = core_open(pdf.c_str());
    CHECK(pages > 0);
    CHECK(std::string(core_missing_pdf()).empty());
    const auto page = picture(0);
    line(50, 60, 200, 90, CORE_HIGHLIGHTER);
    const auto marked = picture(0);
    CHECK(page != marked);
    const auto copy = temp / "sub" / "copy.xopp";
    std::filesystem::create_directories(copy.parent_path());
    CHECK(core_save_copy(copy.c_str()) == 0);
    CHECK(std::distance(std::filesystem::directory_iterator(copy.parent_path()), {}) == 1);
    CHECK(core_open(copy.c_str()) == pages && core_page_elements(0) == 1);
    if (*core_error()) {
        std::printf("%s\n", core_error());
    }
    CHECK(picture(0) == marked);
    // As a PDF for others
    CHECK(core_export_pdf((temp / "export.pdf").c_str()) == 0);
    CHECK(core_open((temp / "export.pdf").c_str()) == pages);
    {
        const auto exported = picture(0);
        size_t different = 0;
        for (size_t i = 0; i < exported.size(); ++i) {
            different += std::abs(exported[i] - marked[i]) > 60;
        }
        CHECK(exported.size() == marked.size() && different < exported.size() / 100);
    }
    CHECK(core_open(copy.c_str()) == pages);
    // And once more from the package
    CHECK(core_save_copy((temp / "sub" / "again.xopp").c_str()) == 0);
    CHECK(core_open((temp / "sub" / "again.xopp").c_str()) == pages && picture(0) == marked);

    // As kept on the device: the PDF beside the file, written once
    CHECK(core_save((temp / "draft.xopp").c_str()) == 0);
    CHECK(std::filesystem::exists(temp / "draft.xopp.bg.pdf"));
    CHECK(core_open((temp / "draft.xopp").c_str()) == pages && picture(0) == marked);
    // The PDF is gone and comes back
    std::filesystem::rename(temp / "draft.xopp.bg.pdf", temp / "other.pdf");
    CHECK(core_open((temp / "draft.xopp").c_str()) == pages && !std::string(core_missing_pdf()).empty());
    CHECK(picture(0) != marked);
    CHECK(core_set_pdf((temp / "other.pdf").c_str()) == 0 && picture(0) == marked);

    std::filesystem::remove_all(temp);
    std::printf(failures ? "%d checks failed\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
