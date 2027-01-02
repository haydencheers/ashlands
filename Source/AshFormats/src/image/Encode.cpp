#include "ash/image/Encode.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ash::image {

namespace {

constexpr int kStep[16] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};  // of 64

struct Bits {
    uint8_t* out;
    int at = 0;
    void put(uint32_t v, int n) {
        for (int i = 0; i < n; ++i, ++at)
            if (v >> i & 1) out[at >> 3] |= uint8_t(1u << (at & 7));
    }
};

// The end colours as they are kept: seven bits each and one shared by all four, the lowest.
struct Ends {
    int c[2][4] = {};
    int low[2] = {};
    int value(int e, int k) const { return c[e][k] << 1 | low[e]; }
};

void quantize(const float e[2][4], Ends& q) {
    for (int i = 0; i < 2; ++i) {
        float best = 1e30f;
        for (int p = 0; p < 2; ++p) {
            float err = 0;
            int c[4];
            for (int k = 0; k < 4; ++k) {
                c[k] = std::clamp(int(std::lround((e[i][k] - float(p)) * 0.5f)), 0, 127);
                const float d = float(c[k] << 1 | p) - e[i][k];
                err += d * d;
            }
            if (err < best) { best = err; q.low[i] = p; std::memcpy(q.c[i], c, sizeof c); }
        }
    }
}

// The best step for each point; gives how far off all are together.
int choose(const uint8_t px[64], const Ends& q, int step[16]) {
    int pal[16][4];
    for (int s = 0; s < 16; ++s)
        for (int k = 0; k < 4; ++k) pal[s][k] = (q.value(0, k) * (64 - kStep[s]) + q.value(1, k) * kStep[s] + 32) >> 6;
    int all = 0;
    for (int i = 0; i < 16; ++i) {
        int best = 1 << 30;
        for (int s = 0; s < 16; ++s) {
            int err = 0;
            for (int k = 0; k < 4; ++k) { const int d = pal[s][k] - px[i * 4 + k]; err += d * d; }
            if (err < best) { best = err; step[i] = s; }
        }
        all += best;
    }
    return all;
}

void encodeChannel(const uint8_t px[64], int channel, uint8_t* out) {
    int lo = 255, hi = 0;
    for (int i = 0; i < 16; ++i) { lo = std::min<int>(lo, px[i * 4 + channel]); hi = std::max<int>(hi, px[i * 4 + channel]); }
    out[0] = uint8_t(hi);
    out[1] = uint8_t(lo);
    uint64_t bits = 0;
    if (hi > lo)
        for (int i = 0; i < 16; ++i) {
            const int s = ((hi - px[i * 4 + channel]) * 7 * 2 + (hi - lo)) / (2 * (hi - lo));  // 0 at hi, 7 at lo
            bits |= uint64_t(s == 0 ? 0 : s == 7 ? 1 : s + 1) << (3 * i);
        }
    for (int i = 0; i < 6; ++i) out[2 + i] = uint8_t(bits >> (8 * i));
}

void halve(const Image& in, Image& out, bool normals) {
    downsample(in, out);
    if (!normals) return;
    for (size_t i = 0; i + 3 < out.rgba.size(); i += 4) {
        float v[3], l = 0;
        for (int k = 0; k < 3; ++k) { v[k] = float(out.rgba[i + k]) / 127.5f - 1; l += v[k] * v[k]; }
        l = std::sqrt(std::max(l, 1e-6f));
        for (int k = 0; k < 3; ++k) out.rgba[i + k] = uint8_t(std::clamp((v[k] / l + 1) * 127.5f + 0.5f, 0.f, 255.f));
    }
}

}  // namespace

void encodeBc7Block(const uint8_t px[64], uint8_t out[16]) {
    float mean[4] = {};
    for (int i = 0; i < 16; ++i) for (int k = 0; k < 4; ++k) mean[k] += float(px[i * 4 + k]) / 16;
    float m[4][4] = {};
    for (int i = 0; i < 16; ++i)
        for (int a = 0; a < 4; ++a) for (int b = 0; b < 4; ++b) m[a][b] += (float(px[i * 4 + a]) - mean[a]) * (float(px[i * 4 + b]) - mean[b]);
    // The line along which the colours differ most.
    float way[4] = {0.5f, 0.6f, 0.5f, 0.3f};
    for (int t = 0; t < 8; ++t) {
        float n[4] = {}, l = 0;
        for (int a = 0; a < 4; ++a) { for (int b = 0; b < 4; ++b) n[a] += m[a][b] * way[b]; l += n[a] * n[a]; }
        if (l < 1e-6f) break;
        l = 1 / std::sqrt(l);
        for (int a = 0; a < 4; ++a) way[a] = n[a] * l;
    }
    float lo = 1e30f, hi = -1e30f;
    for (int i = 0; i < 16; ++i) {
        float t = 0;
        for (int k = 0; k < 4; ++k) t += (float(px[i * 4 + k]) - mean[k]) * way[k];
        lo = std::min(lo, t);
        hi = std::max(hi, t);
    }
    float e[2][4];
    for (int k = 0; k < 4; ++k) { e[0][k] = std::clamp(mean[k] + lo * way[k], 0.f, 255.f); e[1][k] = std::clamp(mean[k] + hi * way[k], 0.f, 255.f); }
    Ends best;
    int step[16] = {}, left = 1 << 30;
    for (int t = 0; t < 3; ++t) {
        Ends q;
        int s[16];
        quantize(e, q);
        const int err = choose(px, q, s);
        if (err >= left) break;
        left = err;
        best = q;
        std::memcpy(step, s, sizeof s);
        if (!err) break;
        // With these steps, the end colours that fit them best.
        float aa = 0, ab = 0, bb = 0, ax[4] = {}, bx[4] = {};
        for (int i = 0; i < 16; ++i) {
            const float b = float(kStep[s[i]]) / 64, a = 1 - b;
            aa += a * a; ab += a * b; bb += b * b;
            for (int k = 0; k < 4; ++k) { ax[k] += a * px[i * 4 + k]; bx[k] += b * px[i * 4 + k]; }
        }
        const float det = aa * bb - ab * ab;
        if (std::abs(det) < 1e-4f) break;
        for (int k = 0; k < 4; ++k) { e[0][k] = std::clamp((ax[k] * bb - bx[k] * ab) / det, 0.f, 255.f); e[1][k] = std::clamp((bx[k] * aa - ax[k] * ab) / det, 0.f, 255.f); }
    }
    if (step[0] > 7) {  // the first point's step is kept in three bits: it must be in the lower half
        std::swap(best.c[0], best.c[1]);
        std::swap(best.low[0], best.low[1]);
        for (int& s : step) s = 15 - s;
    }
    std::memset(out, 0, 16);
    Bits b{out};
    b.put(1u << 6, 7);
    for (int k = 0; k < 4; ++k) { b.put(uint32_t(best.c[0][k]), 7); b.put(uint32_t(best.c[1][k]), 7); }
    b.put(uint32_t(best.low[0]), 1);
    b.put(uint32_t(best.low[1]), 1);
    for (int i = 0; i < 16; ++i) b.put(uint32_t(step[i]), i ? 4 : 3);
}

void encodeBc5Block(const uint8_t px[64], uint8_t out[16]) {
    encodeChannel(px, 0, out);
    encodeChannel(px, 1, out + 8);
}

std::vector<uint8_t> encodeDds(const Image& picture, Packed how) {
    const auto power = [](uint32_t v) { return v && !(v & (v - 1)); };
    if (!power(picture.width) || !power(picture.height) || picture.rgba.size() != size_t(picture.width) * picture.height * 4) return {};
    uint32_t mips = 1;
    for (uint32_t s = std::max(picture.width, picture.height); s > 1; s /= 2) ++mips;
    std::vector<uint8_t> out(148, 0);
    const auto put = [&](size_t at, uint32_t v) { for (int i = 0; i < 4; ++i) out[at + size_t(i)] = uint8_t(v >> (8 * i)); };
    std::memcpy(out.data(), "DDS ", 4);
    put(4, 124); put(8, 0xA1007); put(12, picture.height); put(16, picture.width);
    put(20, std::max(1u, picture.width / 4) * std::max(1u, picture.height / 4) * 16);
    put(28, mips); put(76, 32); put(80, 4);
    std::memcpy(out.data() + 84, "DX10", 4);
    put(108, 0x401008); put(128, how == Packed::Bc7 ? 98 : 83); put(132, 3); put(140, 1);
    Image at = picture, next;
    for (uint32_t m = 0;; ++m) {
        const uint32_t bw = (at.width + 3) / 4, bh = (at.height + 3) / 4;
        size_t o = out.size();
        out.resize(o + size_t(bw) * bh * 16);
        for (uint32_t y = 0; y < bh; ++y)
            for (uint32_t x = 0; x < bw; ++x, o += 16) {
                uint8_t px[64];
                for (uint32_t i = 0; i < 16; ++i) {
                    const uint32_t sx = std::min(x * 4 + i % 4, at.width - 1), sy = std::min(y * 4 + i / 4, at.height - 1);
                    std::memcpy(px + i * 4, &at.rgba[(size_t(sy) * at.width + sx) * 4], 4);
                }
                if (how == Packed::Bc7) encodeBc7Block(px, &out[o]); else encodeBc5Block(px, &out[o]);
            }
        if (m + 1 == mips) break;
        halve(at, next, how == Packed::Bc5);
        std::swap(at, next);
    }
    return out;
}

std::vector<uint8_t> largerAlpha(const Image& from, uint32_t times) {
    const uint32_t w = from.width * times, h = from.height * times;
    std::vector<uint8_t> out(size_t(w) * h);
    const auto weight = [](float t, float k[4]) {  // through the points, without running far past them
        k[0] = ((-0.5f * t + 1) * t - 0.5f) * t;
        k[1] = (1.5f * t - 2.5f) * t * t + 1;
        k[2] = ((-1.5f * t + 2) * t + 0.5f) * t;
        k[3] = (0.5f * t - 0.5f) * t * t;
    };
    const auto at = [&](int x, int y) { return float(from.rgba[(size_t(std::clamp(y, 0, int(from.height) - 1)) * from.width + size_t(std::clamp(x, 0, int(from.width) - 1))) * 4 + 3]); };
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) {
            const float u = (float(x) + 0.5f) / float(times) - 0.5f, v = (float(y) + 0.5f) / float(times) - 0.5f;
            const int i = int(std::floor(u)), j = int(std::floor(v));
            float kx[4], ky[4], sum = 0;
            weight(u - float(i), kx);
            weight(v - float(j), ky);
            for (int b = 0; b < 4; ++b) for (int a = 0; a < 4; ++a) sum += at(i + a - 1, j + b - 1) * kx[a] * ky[b];
            out[size_t(y) * w + x] = uint8_t(std::clamp(sum + 0.5f, 0.f, 255.f));
        }
    return out;
}

}  // namespace ash::image
