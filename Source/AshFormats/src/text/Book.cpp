#include "ash/text/Book.h"

#include <algorithm>
#include <cstdlib>

namespace ash::text {

namespace {

std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out)
        if (c >= 'a' && c <= 'z') c = char(c - 32);
    return out;
}

// NAME="value" or NAME=value within a mark.
bool attribute(std::string_view mark, std::string_view name, std::string& out) {
    const std::string large = upper(mark);
    for (size_t at = large.find(name); at != std::string::npos; at = large.find(name, at + 1)) {
        if (at == 0 || (large[at - 1] != ' ' && large[at - 1] != '"' && large[at - 1] != '\t' && large[at - 1] != '\n')) continue;
        size_t p = at + name.size();
        while (p < mark.size() && mark[p] == ' ') ++p;
        if (p >= mark.size() || mark[p] != '=') continue;
        ++p;
        while (p < mark.size() && mark[p] == ' ') ++p;
        const bool quoted = p < mark.size() && mark[p] == '"';
        if (quoted) ++p;
        const size_t end = quoted ? mark.find('"', p) : mark.find_first_of(" \t\r\n", p);
        out = std::string(mark.substr(p, end == std::string_view::npos ? std::string_view::npos : end - p));
        return true;
    }
    return false;
}

}  // namespace

std::vector<Piece> parseBook(std::string_view markup) {
    std::vector<Piece> out;
    std::vector<Style> before;  // the styles FONT marks will go back to
    Style style;
    Align align = Align::Left;
    bool justBroke = false;
    const auto put = [&](char c) {
        if (out.empty() || out.back().kind != Piece::Kind::Words || !(out.back().style == style) || out.back().align != align) {
            Piece p;
            p.style = style;
            p.align = align;
            out.push_back(p);
        }
        out.back().text += c;
    };
    const auto lineBreak = [&](int times) {
        for (int i = 0; i < times; ++i) {
            Piece p;
            p.kind = Piece::Kind::Break;
            p.style = style;
            out.push_back(p);
        }
    };
    for (size_t i = 0; i < markup.size();) {
        const char c = markup[i];
        if (c == '<') {
            const size_t end = markup.find('>', i);
            if (end == std::string_view::npos) break;
            const std::string_view mark = markup.substr(i + 1, end - i - 1);
            i = end + 1;
            const std::string name = upper(mark.substr(0, mark.find_first_of(" \t\r\n/", mark.empty() || mark[0] != '/' ? 0 : 1)));
            std::string value;
            if (name == "BR" || name == "P" || name == "/P" || name == "DIV") {
                lineBreak(name == "BR" ? 1 : 2);
                justBroke = true;
                if ((name == "DIV" || name == "P") && attribute(mark, "ALIGN", value)) {
                    value = upper(value);
                    align = value == "CENTER" ? Align::Centre : value == "RIGHT" ? Align::Right : Align::Left;
                }
            } else if (name == "/DIV") {
                align = Align::Left;
            } else if (name == "FONT") {
                before.push_back(style);
                if (attribute(mark, "FACE", value)) style.daedric = upper(value).find("DAEDRIC") != std::string::npos;
                if (attribute(mark, "SIZE", value) && std::atoi(value.c_str()) > 0) style.size = std::min(7, std::atoi(value.c_str()));
                if (attribute(mark, "COLOR", value)) style.colour = uint32_t(std::strtoul(value.c_str() + (value[0] == '#' ? 1 : 0), nullptr, 16)) & 0xffffff;
            } else if (name == "/FONT") {
                if (!before.empty()) {
                    style = before.back();
                    before.pop_back();
                }
            } else if (name == "B" || name == "/B") {
                style.bold = name == "B";
            } else if (name == "IMG" && attribute(mark, "SRC", value) && !value.empty()) {
                Piece p;
                p.kind = Piece::Kind::Picture;
                p.text = value;
                p.align = align;
                if (attribute(mark, "WIDTH", value)) p.width = float(std::max(0, std::atoi(value.c_str())));
                if (attribute(mark, "HEIGHT", value)) p.height = float(std::max(0, std::atoi(value.c_str())));
                out.push_back(p);
                justBroke = false;
            }
            continue;
        }
        if (c == '&' && upper(markup.substr(i, 6)) == "&NBSP;") {
            put(' ');
            i += 6;
            justBroke = false;
            continue;
        }
        ++i;
        if (c == '\r') continue;
        if (c == '\n') {
            if (!justBroke) lineBreak(1);
            justBroke = false;
            continue;
        }
        put(c == '\t' ? ' ' : c);
        justBroke = false;
    }
    return out;
}

std::vector<Line> layOut(const std::vector<Piece>& pieces, float width, float maxPicture, float scale, const Measure& measure) {
    std::vector<Line> out;
    Line now;
    bool open = false, afterPicture = false;
    const auto finish = [&](const Style& style) {
        while (!now.runs.empty()) {  // no spaces at the end
            Run& last = now.runs.back();
            const size_t keep = last.text.find_last_not_of(' ');
            if (keep != std::string::npos) {
                if (keep + 1 != last.text.size()) {
                    last.text.resize(keep + 1);
                    last.width = measure.width(last.text, last.style);
                }
                break;
            }
            now.runs.pop_back();
        }
        now.width = now.runs.empty() ? 0.f : now.runs.back().x + now.runs.back().width;
        if (now.runs.empty()) now.height = measure.height(style);
        const float shift = now.align == Align::Centre ? (width - now.width) * 0.5f : now.align == Align::Right ? width - now.width : 0.f;
        for (Run& r : now.runs) r.x += std::max(0.f, shift);
        // One empty line at most between two that say something, none at the start.
        if (!now.runs.empty() || (!out.empty() && (!out.back().runs.empty() || !out.back().picture.empty()))) out.push_back(std::move(now));
        now = Line();
        open = false;
    };
    for (const Piece& p : pieces) {
        if (p.kind == Piece::Kind::Break) {
            if (!open && afterPicture) afterPicture = false;  // it ends the picture's own line
            else finish(p.style);
            continue;
        }
        if (p.kind == Piece::Kind::Picture) {
            if (open) finish(p.style);
            Line l;
            l.align = p.align;
            l.picture = p.text;
            float w = (p.width > 0 ? p.width : 240.f) * scale, h = (p.height > 0 ? p.height : 240.f) * scale;
            const float fit = std::min({1.f, width / w, maxPicture / h});
            w *= fit;
            h *= fit;
            l.pictureX = p.align == Align::Centre ? (width - w) * 0.5f : p.align == Align::Right ? width - w : 0.f;
            l.pictureWidth = l.width = w;
            l.height = h;
            out.push_back(std::move(l));
            afterPicture = true;
            continue;
        }
        afterPicture = false;
        for (size_t i = 0; i < p.text.size();) {  // a word with the spaces after it
            size_t end = p.text.find(' ', i);
            const size_t word = std::min(end, p.text.size());
            end = end == std::string::npos ? p.text.size() : std::min(p.text.find_first_not_of(' ', end), p.text.size());
            const std::string token = p.text.substr(i, end - i), bare = p.text.substr(i, word - i);
            i = end;
            float x = now.runs.empty() ? 0.f : now.runs.back().x + now.runs.back().width;
            if (!now.runs.empty() && x + measure.width(bare, p.style) > width) {
                finish(p.style);
                x = 0;
            }
            if (!open) {
                now.align = p.align;
                open = true;
            }
            if (bare.empty() && now.runs.empty()) continue;  // spaces at the start
            if (now.runs.empty() || !(now.runs.back().style == p.style)) {
                Run r;
                r.x = x;
                r.style = p.style;
                now.runs.push_back(std::move(r));
            }
            Run& r = now.runs.back();
            r.text += token;
            r.width = measure.width(r.text, r.style);
            now.height = std::max(now.height, measure.height(p.style));
        }
    }
    if (open) finish(Style());
    while (!out.empty() && out.back().runs.empty() && out.back().picture.empty()) out.pop_back();
    return out;
}

std::vector<std::pair<size_t, size_t>> pages(const std::vector<Line>& lines, float height) {
    std::vector<std::pair<size_t, size_t>> out;
    const auto empty = [&](size_t i) { return lines[i].runs.empty() && lines[i].picture.empty(); };
    size_t first = 0;
    while (first < lines.size()) {
        if (empty(first)) {
            ++first;
            continue;
        }
        size_t last = first;
        float used = 0;
        while (last < lines.size() && (last == first || used + lines[last].height <= height)) used += lines[last++].height;
        const size_t next = last;
        while (last > first + 1 && empty(last - 1)) --last;
        out.push_back({first, last});
        first = next;
    }
    return out;
}

}  // namespace ash::text
