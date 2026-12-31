#include "ash/script/Format.h"

#include <cmath>
#include <cstdio>

namespace ash::script {

namespace {

// One parsed conversion: %[flags][width][.precision]conv
struct Spec {
    size_t length = 0;      // characters from '%' to the conversion letter inclusive
    std::string flags;
    int width = -1;
    int precision = -1;
    char conv = 0;          // 0: not a conversion
};

bool isConversion(char c) {
    switch (c) {
        case 'f': case 'g': case 'G': case 'e': case 'E':
        case 'd': case 'i': case 's': case 'S': case 'c':
            return true;
        default:
            return false;
    }
}

// Parses at fmt[pos] == '%'. conv = '%' for "%%".
Spec parse(std::string_view fmt, size_t pos) {
    Spec s;
    size_t i = pos + 1;
    if (i < fmt.size() && fmt[i] == '%') {
        s.conv = '%';
        s.length = 2;
        return s;
    }
    while (i < fmt.size() && (fmt[i] == '-' || fmt[i] == '+' || fmt[i] == ' ' || fmt[i] == '0' || fmt[i] == '#'))
        s.flags.push_back(fmt[i++]);
    if (i < fmt.size() && fmt[i] >= '1' && fmt[i] <= '9') {
        s.width = 0;
        while (i < fmt.size() && fmt[i] >= '0' && fmt[i] <= '9' && s.width < 1000) s.width = s.width * 10 + (fmt[i++] - '0');
    }
    if (i < fmt.size() && fmt[i] == '.') {
        ++i;
        s.precision = 0;
        while (i < fmt.size() && fmt[i] >= '0' && fmt[i] <= '9' && s.precision < 100)
            s.precision = s.precision * 10 + (fmt[i++] - '0');
    }
    if (i < fmt.size() && isConversion(fmt[i])) {
        // A conversion letter glued to further letters is a word ("%Gold"), not a conversion,
        // except after explicit flags, width or precision ("%.0fgold" is a number). The data has
        // %faction, %class, %rank, %name: dialogue variables, not conversions.
        bool word = i + 1 < fmt.size() && ((fmt[i + 1] >= 'a' && fmt[i + 1] <= 'z') || (fmt[i + 1] >= 'A' && fmt[i + 1] <= 'Z'));
        bool hasSpec = !s.flags.empty() || s.width >= 0 || s.precision >= 0;
        if (!word || hasSpec) {
            s.conv = fmt[i];
            s.length = i + 1 - pos;
        }
    }
    return s;
}

std::string numberText(const Spec& s, double v) {
    if (!std::isfinite(v)) v = 0;
    std::string f = "%" + s.flags;
    if (s.width >= 0) f += std::to_string(s.width);
    if (s.precision >= 0) f += "." + std::to_string(s.precision);
    char buf[512];
    switch (s.conv) {
        case 'd':
        case 'i': {
            f += "lld";
            double t = std::trunc(v);
            long long n = t >= 9.2e18 ? 9200000000000000000LL : t <= -9.2e18 ? -9200000000000000000LL : (long long)t;
            std::snprintf(buf, sizeof buf, f.c_str(), n);
            break;
        }
        case 'c': {
            f += "c";
            std::snprintf(buf, sizeof buf, f.c_str(), int(static_cast<unsigned char>(int(v))));
            break;
        }
        case 's':
        case 'S':
            f += "g";
            std::snprintf(buf, sizeof buf, f.c_str(), v);
            break;
        default:
            f.push_back(s.conv);
            std::snprintf(buf, sizeof buf, f.c_str(), v);
            break;
    }
    return buf;
}

}  // namespace

size_t formatArgCount(std::string_view fmt) {
    size_t n = 0;
    for (size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] != '%') continue;
        Spec s = parse(fmt, i);
        if (s.conv && s.conv != '%') ++n;
        if (s.length) i += s.length - 1;
    }
    return n;
}

std::string formatText(std::string_view fmt, std::span<const Value> args) {
    std::string out;
    size_t next = 0;
    for (size_t i = 0; i < fmt.size(); ++i) {
        if (fmt[i] != '%') {
            out.push_back(fmt[i]);
            continue;
        }
        Spec s = parse(fmt, i);
        if (!s.conv) {
            out.push_back('%');
            continue;
        }
        i += s.length - 1;
        if (s.conv == '%') {
            out.push_back('%');
            continue;
        }
        Value v = next < args.size() ? args[next] : Value::num(0);
        ++next;
        if ((s.conv == 's' || s.conv == 'S') && v.isString) {
            std::string t(v.text);
            if (s.precision >= 0 && size_t(s.precision) < t.size()) t.resize(size_t(s.precision));
            bool left = s.flags.find('-') != std::string::npos;
            if (s.width > 0 && size_t(s.width) > t.size()) {
                std::string pad(size_t(s.width) - t.size(), ' ');
                t = left ? t + pad : pad + t;
            }
            out += t;
        } else {
            out += numberText(s, v.isString ? 0.0 : v.number);
        }
    }
    return out;
}

}  // namespace ash::script
