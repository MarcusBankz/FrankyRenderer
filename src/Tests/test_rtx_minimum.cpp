#include "Renderer/RtxMinimum.h"
#include <cassert>
#include <initializer_list>

int main()
{
    using namespace RtxMinimum;
    for (int target : {120, 240, 480, 960})
    {
        int w = 240, h = 320, x = target, y = target * 4 / 3;
        assert(Prepare(200, w, h, x, y));
        assert(w == 480 && h == 640);
        assert(x == (target == 960 ? 960 : 486));
        assert(y == (target == 960 ? 1280 : 648));
    }
    {
        int w = 240, h = 320, x = 960, y = 1280;
        assert(!Prepare(Off, w, h, x, y));
        assert(!Prepare(103, w, h, x, y));
        assert(Prepare(Auto, w, h, x, y));
        assert(w == 244 && h == 324 && x == 960 && y == 1280);
        w = 8192;
        h = 8192;
        assert(!Prepare(200, w, h, x, y));
        assert(w == 8192 && h == 8192 && x == 960 && y == 1280);
    }
    auto check = [](int scale, int w, int h, int x, int y, int expectedW, int expectedH)
    {
        Apply(scale, w, h, x, y);
        assert(x == expectedW && y == expectedH);
        Apply(scale, w, h, x, y);
        assert(x == expectedW && y == expectedH);
    };
    check(Off, 1920, 1080, 960, 540, 960, 540);
    check(Auto, 1920, 1080, 1920, 1080, 1940, 1092);
    check(Auto, 1920, 1080, 1922, 1080, 1922, 1080);
    check(Auto, 3840, 2160, 1280, 720, 3880, 2182);
    check(Auto, 1079, 1919, 540, 960, 1090, 1940);
    check(Auto, 1920, 1080, 0, 0, 0, 0);
    check(200, 8192, 8192, 640, 480, 16384, 16384);
    check(105, 1920, 1080, 960, 540, 2016, 1134);
    check(105, 1920, 1080, 3840, 2160, 3840, 2160);
    check(200, 8193, 8192, 640, 480, 640, 480);
    check(103, 1280, 720, 1280, 720, 1280, 720);
    check(105, 0, 720, 1280, 720, 1280, 720);
    for (int scale : {101, 102, 105, 110, 115, 125, 150, 200})
        for (int w = 1; w <= 8192; ++w)
        {
            int x = 1, y = 1, h = 8193 - w;
            Apply(scale, w, h, x, y);
            assert(x <= 16384 && y <= 16384 && !(x % 2) && !(y % 2));
            assert(x * 100 >= w * scale && x * 100 < w * scale + 200);
            assert(y * 100 >= h * scale && y * 100 < h * scale + 200);
        }
}
