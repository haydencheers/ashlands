// Books and scrolls as they are written (B-050): the marks in BOOK TEXT read into pieces, lines of a given width made
// from those, and pages from the lines. How wide words are is the caller's to say.
//
// What the marks in the three masters are (counted over their 667 books): BR, P, DIV ALIGN (center, left), FONT with
// SIZE (3 is the usual), COLOR and FACE (Magic Cards, Daedric), IMG with SRC, WIDTH and HEIGHT, and B in one book.
#pragma once

#include "ash/Export.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ash::text {

struct Style {
    bool daedric = false, bold = false;
    int size = 3;         // 1 to 7, as written
    uint32_t colour = 0;  // 0xRRGGBB
    bool operator==(const Style&) const = default;
};

enum class Align { Left, Centre, Right };

struct Piece {
    enum class Kind { Words, Break, Picture } kind = Kind::Words;
    std::string text;  // the words (UTF-8), or the picture's name as written
    Style style;
    Align align = Align::Left;
    float width = 0, height = 0;  // of a picture, as written; 0 if not
};

// A line break in the text itself shows as one, unless a mark has just broken the line (as the release papers need).
ASH_API std::vector<Piece> parseBook(std::string_view markup);

struct Run {
    float x = 0, width = 0;
    std::string text;
    Style style;
};
struct Line {
    Align align = Align::Left;
    float width = 0, height = 0;
    std::vector<Run> runs;             // none in an empty line
    std::string picture;               // else its name, and where it goes across the line
    float pictureX = 0, pictureWidth = 0;
};

struct Measure {
    std::function<float(const std::string&, const Style&)> width;
    std::function<float(const Style&)> height;  // of a line in that style
};

// Pictures are shown at `scale` times their written size, made smaller to fit the width and maxPicture.
ASH_API std::vector<Line> layOut(const std::vector<Piece>& pieces, float width, float maxPicture, float scale, const Measure& measure);

// The lines of each page, first and one past the last. No page begins or ends with empty lines.
ASH_API std::vector<std::pair<size_t, size_t>> pages(const std::vector<Line>& lines, float height);

}  // namespace ash::text
