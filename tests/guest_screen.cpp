// SPDX-License-Identifier: GPL-2.0-or-later
#include "../android-personal/app/guest_screen.h"
#include <algorithm>
#include <iostream>
#include <vector>

int main() {
    constexpr unsigned w=640,h=480;
    std::vector<uint32_t> pixels(w*h);
    auto looksLikeOptions=[&] { return spin_options_screen(pixels.data(),w,h); };
    if (looksLikeOptions()) return 1;
    pixels[23*w+17]=pixels[391*w+32]=0xff0000ffu;
    pixels[97*w+417]=0xff555555u;
    pixels[282*w+512]=0xff454545u;
    if (!looksLikeOptions()) return 2;

    // The locked-level popup covers the last Options sample. Windows draws
    // the title bar in blue and the message on its white panel.
    pixels[282*w+512]=0xffc07475u;
    if (looksLikeOptions()) return 3;
    for (unsigned y=169;y<187;++y)
        std::fill_n(pixels.begin()+y*w+140,370,0xffdd0000u);
    for (unsigned y=199;y<275;++y)
        std::fill_n(pixels.begin()+y*w+140,370,0xffffffffu);
    if (!looksLikeOptions()) return 4;
    pixels[23*w+17]=0xff000000u;
    if (looksLikeOptions()) return 5;
    std::cout << "Guest Options detection handles an obstructing modal dialog\n";
}
