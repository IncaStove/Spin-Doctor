// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef SPIN_GUEST_SCREEN_H
#define SPIN_GUEST_SCREEN_H
#include <stdbool.h>
#include <stdint.h>

// Android stores the guest as opaque ABGR. The original options screen has a
// saturated red surround and a grey panel. A centred Windows dialog covers
// part of that panel, including the old probe at (512, 282).
static bool spin_options_screen(const uint32_t *pixels, unsigned width, unsigned height) {
    if (width != 640 || height != 480) return false;
    if ((pixels[23 * width + 17] & 0xffffffu) != 0x0000ffu ||
        (pixels[391 * width + 32] & 0xffffffu) != 0x0000ffu) return false;
    if ((pixels[97 * width + 417] & 0xffffffu) != 0x555555u) return false;
    if ((pixels[282 * width + 512] & 0xffffffu) == 0x454545u) return true;

    // Find the blue title bar over a white dialog body near the screen centre.
    for (unsigned y = 135; y < 225; ++y) {
        unsigned band = 0;
        for (unsigned x = 130; x < 510; ++x) {
            uint32_t color = pixels[y * width + x] & 0xffffffu;
            bool blue = (color >> 16) >= 128 && (color & 0x00ffffu) < 0x3030u;
            uint32_t body = pixels[(y + 24) * width + x] & 0xffffffu;
            if (blue && body == 0xffffffu) {
                if (++band >= 28) return true;
            } else band = 0;
        }
    }
    return false;
}
#endif
