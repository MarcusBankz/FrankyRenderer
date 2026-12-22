#pragma once

namespace RtxMinimum
{
inline constexpr int Auto = 0, Off = 100;

constexpr bool Valid(int percent)
{
    return percent == Off || percent == Auto || percent == 101 || percent == 102 || percent == 105 ||
           percent == 110 || percent == 115 || percent == 125 || percent == 150 || percent == 200;
}

// Change only the intermediate GPU output. Auto preserves any eligible natural upscale.
constexpr void Apply(int percent, int w, int h, int& outW, int& outH)
{
    constexpr int limit = 16384;
    if (percent == Off || !Valid(percent) || w < 1 || h < 1 || w > limit || h > limit || outW < 1 || outH < 1)
        return;
    if (percent == Auto)
    {
        if (outW >= w && outH >= h && (outW > w || outH > h))
            return;
        percent = 101;
    }
    // Round up to even dimensions. Keep the original target if the request cannot fit.
    const int width = 2 * ((w * percent + 199) / 200);
    const int height = 2 * ((h * percent + 199) / 200);
    if (width > limit || height > limit)
        return;
    if (outW < width)
        outW = width;
    if (outH < height)
        outH = height;
}
}
