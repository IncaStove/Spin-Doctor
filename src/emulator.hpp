// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <windows.h>
#include <array>
#include <filesystem>
#include <cstdint>
void buildGameZip(const std::filesystem::path& game, const std::filesystem::path& runtime,
                  const std::filesystem::path& directory, bool clockwerx);

class Emulator {
public:
    ~Emulator();
    void open(const std::filesystem::path& folder, bool resume);
    void close(bool checkpoint);
    void save(const wchar_t* name);
    void load(const wchar_t* name);
    static double clockMilliseconds();
    void update(double now);
    void resumeTiming();
    bool hasVideo() const;
    uint64_t videoRevision() const;
    void blit(HDC dc, int x, int y, int displayWidth, int displayHeight);
    void key(unsigned virtualKey, bool down);
    void pointer(int x, int y);
    void click(bool down);
    void gamepad(unsigned buttons, short x, short y, const std::array<int, 6>& mapping);
};
