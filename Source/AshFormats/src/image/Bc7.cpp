#include "ash/image/Bc7.h"

#include <cstring>

namespace ash::image {
namespace {

#include "Bc7Tables.inc"

struct Mode {
    int subsets, partitionBits, rotationBits, selectorBits, colorBits, alphaBits, endpointP, sharedP, indexBits, indexBits2;
};
constexpr Mode kModes[8] = {
    {3, 4, 0, 0, 4, 0, 1, 0, 3, 0}, {2, 6, 0, 0, 6, 0, 0, 1, 3, 0}, {3, 6, 0, 0, 5, 0, 0, 0, 2, 0}, {2, 6, 0, 0, 7, 0, 1, 0, 2, 0},
    {1, 0, 2, 1, 5, 6, 0, 0, 2, 3}, {1, 0, 2, 0, 7, 8, 0, 0, 2, 2}, {1, 0, 0, 0, 7, 7, 1, 0, 4, 0}, {2, 6, 0, 0, 5, 5, 1, 0, 2, 0},
};
constexpr int kWeights2[4] = {0, 21, 43, 64};
constexpr int kWeights3[8] = {0, 9, 18, 27, 37, 46, 55, 64};
constexpr int kWeights4[16] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};

struct Bits {
    const uint8_t* p;
    int at = 0;
    int take(int n) {
        int v = 0;
        for (int i = 0; i < n; ++i, ++at) v |= ((p[at >> 3] >> (at & 7)) & 1) << i;
        return v;
    }
};

int mix(int a, int b, int index, int bits) {
    const int w = bits == 2 ? kWeights2[index] : bits == 3 ? kWeights3[index] : kWeights4[index];
    return ((64 - w) * a + w * b + 32) >> 6;
}

void bc4(const uint8_t* b, uint8_t* out) {  // every fourth byte of out
    int v[8] = {b[0], b[1]};
    if (v[0] > v[1])
        for (int i = 1; i < 7; ++i) v[i + 1] = ((7 - i) * v[0] + i * v[1] + 3) / 7;
    else {
        for (int i = 1; i < 5; ++i) v[i + 1] = ((5 - i) * v[0] + i * v[1] + 2) / 5;
        v[6] = 0;
        v[7] = 255;
    }
    Bits bits{b + 2};
    for (int i = 0; i < 16; ++i) out[i * 4] = uint8_t(v[bits.take(3)]);
}

}  // namespace

void decodeBc7Block(const uint8_t* block, uint8_t* rgba) {
    std::memset(rgba, 0, 64);
    int m = 0;
    while (m < 8 && !(block[0] >> m & 1)) ++m;
    if (m == 8) return;
    const Mode& mode = kModes[m];
    Bits bits{block, m + 1};
    const int partition = bits.take(mode.partitionBits);
    const int rotation = bits.take(mode.rotationBits);
    const int selector = bits.take(mode.selectorBits);

    int ends[6][4];
    const int count = mode.subsets * 2;
    for (int c = 0; c < 4; ++c)
        for (int e = 0; e < count; ++e) ends[e][c] = c < 3 ? bits.take(mode.colorBits) : mode.alphaBits ? bits.take(mode.alphaBits) : 255;
    int p[6] = {};
    if (mode.endpointP) for (int e = 0; e < count; ++e) p[e] = bits.take(1);
    if (mode.sharedP) for (int s = 0; s < mode.subsets; ++s) p[s * 2] = p[s * 2 + 1] = bits.take(1);
    for (int e = 0; e < count; ++e)
        for (int c = 0; c < 4; ++c) {
            int n = c < 3 ? mode.colorBits : mode.alphaBits;
            if (!n) continue;
            if (mode.endpointP || mode.sharedP) { ends[e][c] = ends[e][c] << 1 | p[e]; ++n; }
            ends[e][c] = ends[e][c] << (8 - n) | ends[e][c] >> (2 * n - 8);
        }

    auto subsetOf = [&](int i) { return mode.subsets == 1 ? 0 : mode.subsets == 2 ? kPartition2[partition] >> i & 1 : int(kPartition3[partition] >> (2 * i) & 3); };
    auto anchor = [&](int i) {
        return i == 0 || (mode.subsets == 2 && i == kAnchor2[partition]) || (mode.subsets == 3 && (i == kAnchor3a[partition] || i == kAnchor3b[partition]));
    };
    int first[16], second[16] = {};
    for (int i = 0; i < 16; ++i) first[i] = bits.take(mode.indexBits - (anchor(i) ? 1 : 0));
    if (mode.indexBits2) for (int i = 0; i < 16; ++i) second[i] = bits.take(mode.indexBits2 - (i == 0 ? 1 : 0));

    for (int i = 0; i < 16; ++i) {
        const int* a = ends[subsetOf(i) * 2];
        const int* b = ends[subsetOf(i) * 2 + 1];
        int color = first[i], colorBits = mode.indexBits, alpha = color, alphaBits = colorBits;
        if (mode.indexBits2) {
            alpha = second[i];
            alphaBits = mode.indexBits2;
            if (selector) { const int t = color, u = colorBits; color = alpha; colorBits = alphaBits; alpha = t; alphaBits = u; }
        }
        uint8_t* o = rgba + i * 4;
        for (int c = 0; c < 3; ++c) o[c] = uint8_t(mix(a[c], b[c], color, colorBits));
        o[3] = uint8_t(mix(a[3], b[3], alpha, alphaBits));
        if (rotation) { const uint8_t t = o[3]; o[3] = o[rotation - 1]; o[rotation - 1] = t; }
    }
}

void decodeBc5Block(const uint8_t* block, uint8_t* rgba) {
    for (int i = 0; i < 16; ++i) { rgba[i * 4 + 2] = 0; rgba[i * 4 + 3] = 255; }
    bc4(block, rgba);
    bc4(block + 8, rgba + 1);
}

}  // namespace ash::image
