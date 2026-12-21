// SPDX-License-Identifier: GPL-2.0-or-later
#ifndef SPIN_TOUCH_POINTER_H
#define SPIN_TOUCH_POINTER_H

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

struct spin_pointer_position { int x, y; };

static bool arrow_at(const uint32_t *pixels, unsigned width, unsigned height, unsigned x, unsigned y) {
    // The Windows default arrow's black outline and white diagonal interior.
    // Points near its tip remain usable when the tail is clipped at an edge.
    static const struct { unsigned x, y; uint32_t color; } pattern[] = {
        {0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 1, 0xffffff}, {2, 1, 0},
        {0, 2, 0}, {1, 2, 0xffffff}, {2, 2, 0xffffff}, {3, 2, 0},
        {0, 4, 0}, {2, 4, 0xffffff}, {4, 4, 0xffffff}, {5, 4, 0},
        {0, 6, 0}, {3, 6, 0xffffff}, {6, 6, 0xffffff}, {7, 6, 0},
        {0, 9, 0}, {4, 9, 0xffffff}, {9, 9, 0xffffff}, {10, 9, 0},
        {4, 11, 0}, {5, 11, 0xffffff}, {6, 11, 0xffffff}, {7, 11, 0}
    };
    unsigned visible = 0;
    for (unsigned i = 0; i < sizeof(pattern) / sizeof(pattern[0]); i++) {
        unsigned px = x + pattern[i].x, py = y + pattern[i].y;
        if (px >= width || py >= height) continue;
        if ((pixels[py * width + px] & 0xffffff) != pattern[i].color) return false;
        visible++;
    }
    return visible >= 12;
}

static bool find_arrow(const uint32_t *pixels, unsigned width, unsigned height,
                       struct spin_pointer_position *position) {
    int best_distance = width + height + 1;
    struct spin_pointer_position best = *position;
    for (unsigned y = 0; y + 4 < height; y++) {
        for (unsigned x = 0; x + 4 < width; x++) {
            if (!arrow_at(pixels, width, height, x, y)) continue;
            int distance = abs((int)x - position->x) + abs((int)y - position->y);
            if (distance < best_distance) {
                best = (struct spin_pointer_position){(int)x, (int)y};
                best_distance = distance;
            }
        }
    }
    if (best_distance > (int)(width + height)) return false;
    *position = best;
    return true;
}

static int pointer_step(int delta) {
    if (!delta) return 0;
    int step = delta / 4;
    if (!step) return delta > 0 ? 1 : -1;
    if (step > 44) return 44;
    if (step < -44) return -44;
    return step;
}

#endif
