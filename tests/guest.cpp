// SPDX-License-Identifier: GPL-2.0-or-later
#define NOMINMAX
#include <windows.h>
#include "emulator.hpp"
#include <filesystem>
#include <iostream>

int wmain(int argc,wchar_t** argv) {
    if (argc!=4 && argc!=5) return 2;
    try {
        const std::filesystem::path destination=argv[3];
        buildGameZip(argv[1],argv[2],destination,argc==5);
        std::cerr << "Imported fixture\n";
        Emulator emulator;
        emulator.open(destination,false);
        std::cerr << "Opened guest\n";
        const auto start=Emulator::clockMilliseconds();
        for (unsigned i=0;i<180;++i) emulator.update(start+16*i);
        if (!emulator.hasVideo()) throw std::runtime_error("DOSBox Pure did not produce video");
        std::cerr << "Rendered guest\n";
        emulator.save(L"quick.bin");
        std::cerr << "Saved guest\n";
        emulator.load(L"quick.bin");
        std::cerr << "Restored guest\n";
        emulator.close(true);
        std::cerr << "Closed guest\n";
        emulator.open(destination,true);
        const auto resumed=Emulator::clockMilliseconds();
        for (unsigned i=0;i<30;++i) emulator.update(resumed+16*i);
        emulator.close(false);
        if (!std::filesystem::exists(destination/L"suspend.bin")) throw std::runtime_error("Missing suspend save");
        std::cout << "Game import, DOSBox Pure video, quick save, quick load and suspend resume passed\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
