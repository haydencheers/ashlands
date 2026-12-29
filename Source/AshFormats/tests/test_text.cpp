// Books as written (ash/text/Book.h) and the original's own fonts (ash/text/FontFile.h).
#include <cstring>

#include "ash/esm/WorldDatabase.h"
#include "ash/text/Book.h"
#include "ash/text/FontFile.h"
#include "ash/vfs/FileSystem.h"
#include "ash/vfs/Ownership.h"
#include "test.h"

using namespace ash;

namespace {
// Every letter 10 wide, twice that in Daedric; a line 20 high.
const text::Measure kPlain{[](const std::string& s, const text::Style& style) { return float(s.size()) * (style.daedric ? 20.f : 10.f); }, [](const text::Style&) { return 20.f; }};
std::string all(const text::Line& l) {
    std::string out;
    for (const text::Run& r : l.runs) out += r.text;
    return out;
}
}  // namespace

TEST(text_book_marks) {
    const auto p = text::parseBook("<DIV ALIGN=\"CENTER\"><FONT COLOR=\"640F0F\" SIZE=\"3\" FACE=\"Magic Cards\">One<BR>\r\n<FONT FACE=\"Daedric\">two</FONT> three<BR><IMG SRC=\"a b.tga\" WIDTH=\"96\" HEIGHT=\"48\"><BR><DIV ALIGN=\"LEFT\">four\nfive");
    const auto lines = text::layOut(p, 1000, 1000, 1, kPlain);
    CHECK(lines.size() == 6);
    if (lines.size() != 6) return;
    CHECK(all(lines[0]) == "One" && lines[0].align == text::Align::Centre && lines[0].runs[0].x == 485.f);
    CHECK(lines[0].runs[0].style.colour == 0x640F0F && !lines[0].runs[0].style.daedric);
    CHECK(lines[1].runs.size() == 2 && lines[1].runs[0].style.daedric && lines[1].runs[0].text == "two");
    CHECK(lines[1].runs[1].text == " three" && !lines[1].runs[1].style.daedric && lines[1].runs[1].style.colour == 0x640F0F);
    CHECK(lines[2].picture == "a b.tga" && lines[2].pictureWidth == 96 && lines[2].height == 48 && lines[2].pictureX == 452);
    CHECK(lines[3].runs.empty() && lines[3].picture.empty());
    CHECK(all(lines[4]) == "four" && lines[4].runs[0].x == 0);
    CHECK(all(lines[5]) == "five");
}

TEST(text_book_wraps_and_pages) {
    auto lines = text::layOut(text::parseBook("aaa bbb  ccc ddd<P>e<P><P><P>f<BR>"), 80, 100, 1, kPlain);
    CHECK(lines.size() == 6);  // two, empty, e, empty, f
    if (lines.size() != 6) return;
    CHECK(all(lines[0]) == "aaa bbb" && all(lines[1]) == "ccc ddd" && lines[2].runs.empty() && all(lines[3]) == "e" && lines[4].runs.empty() && all(lines[5]) == "f");
    const auto pages = text::pages(lines, 60);
    CHECK(pages.size() == 2);
    CHECK(pages[0] == std::make_pair(size_t(0), size_t(2)) && pages[1] == std::make_pair(size_t(3), size_t(6)));
    // a picture is made to fit, and one higher than the page still gets one
    lines = text::layOut(text::parseBook("<IMG SRC=\"x\" WIDTH=\"200\" HEIGHT=\"100\">"), 100, 100, 1, kPlain);
    CHECK(lines.size() == 1 && lines[0].pictureWidth == 100 && lines[0].height == 50);
    CHECK(text::pages(lines, 10).size() == 1);
    // a mark that never ends, an empty book
    CHECK(text::layOut(text::parseBook("a<FONT"), 80, 100, 1, kPlain).size() == 1);
    CHECK(text::layOut(text::parseBook(""), 80, 100, 1, kPlain).empty());
}

TEST(text_font_file_refuses_rubbish) {
    text::FontFile f;
    image::Image img;
    std::string err;
    CHECK(!text::readFont(std::vector<uint8_t>(100), f, err));
    CHECK(!text::readFont(std::vector<uint8_t>(20000, 0xff), f, err));
    std::vector<uint8_t> tex(20);
    tex[0] = tex[4] = 100;
    CHECK(!text::readFontPicture(tex, img, err));
}

// On the player's own files: every picture a book asks for is there, and the Daedric font has the letters books write in it.
TEST(text_books_of_the_game) {
    if (ashtest::dataDir().empty()) { ashtest::g_skipped = true; return; }
    esm::WorldDatabase db;
    vfs::FileSystem files;
    std::string err;
    CHECK(files.openDataFiles(ashtest::dataDir(), vfs::requiredArchives(), err));
    for (const char* m : {"/Morrowind.esm", "/Tribunal.esm", "/Bloodmoon.esm"}) CHECK(db.addFile(ashtest::dataDir() + m, err));
    std::vector<uint8_t> bytes;
    text::FontFile font;
    image::Image img;
    CHECK(files.read("fonts/daedric_font.fnt", bytes, err) && text::readFont(bytes, font, err));
    CHECK(files.read("fonts/" + font.picture + ".tex", bytes, err) && text::readFontPicture(bytes, img, err));
    CHECK(img.width == 128 && img.height == 128);
    int books = 0, pictures = 0, daedric = 0, missing = 0, letters = 0, lacking = 0;
    for (const auto& [id, base] : db.baseObjects()) {
        if (!base.book) continue;
        ++books;
        bool any = false;
        for (const text::Piece& p : text::parseBook(esm::toUtf8(base.book->text))) {
            if (p.kind == text::Piece::Kind::Picture) {
                ++pictures;
                if (files.resolveBookArt(p.text, int(p.width), int(p.height)).empty()) { ++missing; std::printf("  no picture %s in %s\n", p.text.c_str(), id.c_str()); }
            }
            if (p.kind != text::Piece::Kind::Words || !p.style.daedric) continue;
            any = true;
            for (const char c : p.text)
                if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) { ++letters; lacking += font.glyphs[uint8_t(c)].drawn() ? 0 : 1; }
        }
        daedric += any ? 1 : 0;
    }
    std::printf("  %d books, %d pictures (%d missing), %d with Daedric (%d letters, %d not in the font)\n", books, pictures, missing, daedric, letters, lacking);
    CHECK(books > 600 && pictures > 30 && daedric > 100);
    CHECK(missing == 1);  // Adren_note is in none of the game's files
    CHECK(lacking * 20 < letters);
}
