// SPDX-License-Identifier: GPL-2.0-or-later
// Windows host for the supplied runner.c libretro callbacks.
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>
#include <xinput.h>
#include "emulator.hpp"
#include "libretro.h"
#include <algorithm>
#include <array>
#include <fstream>
#include <stdexcept>
#include <vector>
#include <cstring>
#include <chrono>

namespace {
struct CoreApi {
    HMODULE module = nullptr;
    decltype(&::retro_set_environment) retro_set_environment = nullptr;
    decltype(&::retro_set_video_refresh) retro_set_video_refresh = nullptr;
    decltype(&::retro_set_audio_sample) retro_set_audio_sample = nullptr;
    decltype(&::retro_set_audio_sample_batch) retro_set_audio_sample_batch = nullptr;
    decltype(&::retro_set_input_poll) retro_set_input_poll = nullptr;
    decltype(&::retro_set_input_state) retro_set_input_state = nullptr;
    decltype(&::retro_init) retro_init = nullptr;
    decltype(&::retro_load_game) retro_load_game = nullptr;
    decltype(&::retro_deinit) retro_deinit = nullptr;
    decltype(&::retro_get_system_av_info) retro_get_system_av_info = nullptr;
    decltype(&::retro_run) retro_run = nullptr;
    decltype(&::retro_unload_game) retro_unload_game = nullptr;
    decltype(&::retro_serialize_size) retro_serialize_size = nullptr;
    decltype(&::retro_serialize) retro_serialize = nullptr;
    decltype(&::retro_unserialize) retro_unserialize = nullptr;

    template <typename Function> void bind(Function& destination,const char* name) {
        destination=reinterpret_cast<Function>(GetProcAddress(module,name));
        if (!destination) throw std::runtime_error(std::string("Missing DOSBox Pure function ")+name);
    }
    void open() {
        wchar_t executable[32768]{};
        GetModuleFileNameW(nullptr,executable,DWORD(std::size(executable)));
        const auto path=std::filesystem::path(executable).parent_path()/L"spin_dosbox.dll";
        module=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module) throw std::runtime_error("Could not load spin_dosbox.dll beside Personal");
        try {
            bind(retro_set_environment,"retro_set_environment");
            bind(retro_set_video_refresh,"retro_set_video_refresh");
            bind(retro_set_audio_sample,"retro_set_audio_sample");
            bind(retro_set_audio_sample_batch,"retro_set_audio_sample_batch");
            bind(retro_set_input_poll,"retro_set_input_poll");
            bind(retro_set_input_state,"retro_set_input_state");
            bind(retro_init,"retro_init");
            bind(retro_load_game,"retro_load_game");
            bind(retro_deinit,"retro_deinit");
            bind(retro_get_system_av_info,"retro_get_system_av_info");
            bind(retro_run,"retro_run");
            bind(retro_unload_game,"retro_unload_game");
            bind(retro_serialize_size,"retro_serialize_size");
            bind(retro_serialize,"retro_serialize");
            bind(retro_unserialize,"retro_unserialize");

        } catch (...) { close(); throw; }
    }
    void close() noexcept {
        if (module) FreeLibrary(module);
        *this={};
    }
};
CoreApi api;

constexpr unsigned side = 2048;
std::filesystem::path directory;
std::string directoryUtf8, contentUtf8;
std::array<uint32_t, side*side> pixels{};
std::vector<int16_t> samples;
struct AudioChunk { WAVEHDR header{}; std::vector<int16_t> samples; };
std::array<AudioChunk, 8> chunks;
HWAVEOUT audio = nullptr;
unsigned width = 0, height = 0, sampleRate = 48000, previousButtons = 0;
retro_pixel_format pixelFormat = RETRO_PIXEL_FORMAT_0RGB1555;
retro_keyboard_event_t guestKey = nullptr;
int prevX = 0, prevY = 0, dx = 0, dy = 0, stickX = 0, stickY = 0;
bool seenPointer = false, button = false, padButton = false, running = false;
double fps = 60, nextFrame = 0;
double autosave = 0;
uint64_t videoSerial = 0;

void logCore(retro_log_level level, const char* format, ...) {
    if (level < RETRO_LOG_WARN) return;
    char text[2048];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    OutputDebugStringA(text);
}
bool environment(unsigned command, void* data) {
    switch (command) {
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *static_cast<const char**>(data) = directoryUtf8.c_str(); return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE:
        *static_cast<bool*>(data) = true; return true;
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        static_cast<retro_log_callback*>(data)->log = logCore; return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        pixelFormat = *static_cast<retro_pixel_format*>(data); return true;
    case RETRO_ENVIRONMENT_SET_KEYBOARD_CALLBACK:
        guestKey = static_cast<retro_keyboard_callback*>(data)->callback; return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        auto& variable = *static_cast<retro_variable*>(data);
        constexpr retro_variable options[] = {
            {"dosbox_pure_machine", "svga_et4000"}, {"dosbox_pure_sblaster_type", "sb16"},
            {"dosbox_pure_sblaster_conf", "A220 I7 D1 H5"}, {"dosbox_pure_audiorate", "48000"},
            {"dosbox_pure_mouse_input", "virtual"}
        };
        variable.value = nullptr;
        for (auto option : options) if (strcmp(variable.key,option.key)==0) {
            variable.value = option.value;
            return true;
        }
        return false;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
        *static_cast<bool*>(data) = false; return true;
    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO: {
        const auto av = static_cast<const retro_system_av_info*>(data);
        fps = av->timing.fps;
        sampleRate = unsigned(av->timing.sample_rate);
        return true;
    }
    case RETRO_ENVIRONMENT_SET_GEOMETRY: return true;
    default: return false;
    }
}
void video(const void* data, unsigned w, unsigned h, size_t pitch) {
    if (!data || !w || !h || w > side || h > side) return;
    width = w;
    height = h;
    ++videoSerial;
    for (unsigned y = 0; y < h; ++y) {
        const auto* row = static_cast<const uint8_t*>(data) + y*pitch;
        auto* dest = pixels.data() + y*w;
        if (pixelFormat == RETRO_PIXEL_FORMAT_XRGB8888) {
            memcpy(dest,row,w*sizeof(uint32_t));
        } else {
            const bool rgb565 = pixelFormat == RETRO_PIXEL_FORMAT_RGB565;
            const unsigned green = rgb565 ? 63 : 31;
            for (unsigned x = 0; x < w; ++x) {
                uint16_t value;
                memcpy(&value, row + x*2, sizeof(value));
                const unsigned r = ((value >> (rgb565 ? 11 : 10)) & 31)*255/31;
                const unsigned g = ((value >> 5) & green)*255/green;
                const unsigned b = (value & 31)*255/31;
                dest[x] = 0xff000000 | (r<<16) | (g<<8) | b;
            }
        }
    }
}
size_t audioBatch(const int16_t* data, size_t frames) {
    samples.insert(samples.end(), data, data + frames*2);
    return frames;
}
void audioSample(int16_t left,int16_t right) {
    samples.push_back(left);
    samples.push_back(right);
}
void playAudio() {
    if (samples.empty()) return;
    if (!audio) {
        WAVEFORMATEX format{WAVE_FORMAT_PCM,2,sampleRate,sampleRate*4,4,16,0};
        if (waveOutOpen(&audio,WAVE_MAPPER,&format,0,0,CALLBACK_NULL)!=MMSYSERR_NOERROR) {
            samples.clear();
            return;
        }
    }
    for (auto& chunk : chunks) {
        auto& header = chunk.header;
        if ((header.dwFlags & WHDR_PREPARED) && !(header.dwFlags & WHDR_DONE)) continue;
        if (header.dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(audio,&header,sizeof(header));
        chunk.samples.swap(samples);
        header = {};
        header.lpData = reinterpret_cast<LPSTR>(chunk.samples.data());
        header.dwBufferLength = DWORD(chunk.samples.size()*sizeof(int16_t));
        if (waveOutPrepareHeader(audio,&header,sizeof(header))==MMSYSERR_NOERROR) {
            if (waveOutWrite(audio,&header,sizeof(header))!=MMSYSERR_NOERROR)
                waveOutUnprepareHeader(audio,&header,sizeof(header));
        }
        break;
    }
    samples.clear();
}
void poll() {}
int16_t input(unsigned port,unsigned device,unsigned,unsigned id) {
    if (port != 0 || device != RETRO_DEVICE_MOUSE) return 0;
    if (id == RETRO_DEVICE_ID_MOUSE_X) return int16_t(std::clamp(dx+stickX,-127,127));
    if (id == RETRO_DEVICE_ID_MOUSE_Y) return int16_t(std::clamp(dy+stickY,-127,127));
    return id == RETRO_DEVICE_ID_MOUSE_LEFT && (button || padButton);
}
unsigned mapKey(unsigned key) {
    if (key >= 'A' && key <= 'Z') return key-'A'+RETROK_a;
    if (key >= '0' && key <= '9') return key;
    if (key >= VK_F1 && key <= VK_F12) return key-VK_F1+RETROK_F1;
    switch (key) {
    case VK_ESCAPE: return RETROK_ESCAPE;
    case VK_RETURN: return RETROK_RETURN;
    case VK_SPACE: return RETROK_SPACE;
    case VK_BACK: return RETROK_BACKSPACE;
    case VK_TAB: return RETROK_TAB;
    case VK_SHIFT: return RETROK_LSHIFT;
    case VK_CONTROL: return RETROK_LCTRL;
    case VK_MENU: return RETROK_LALT;
    case VK_UP: return RETROK_UP;
    case VK_DOWN: return RETROK_DOWN;
    case VK_LEFT: return RETROK_LEFT;
    case VK_RIGHT: return RETROK_RIGHT;
    default: return RETROK_UNKNOWN;
    }
}
}
Emulator::~Emulator() { close(false); }
void Emulator::open(const std::filesystem::path& folder, bool resume) {
    close(false);
    directory = folder;
    auto original = folder / L"game.zip";
    if (!std::filesystem::exists(original)) throw std::runtime_error("Import both game and runtime first");
    auto utf8 = [](const std::filesystem::path& p) {
        auto value = p.u8string();
        return std::string(value.begin(),value.end());
    };
    directoryUtf8 = utf8(folder);
    contentUtf8 = utf8(original);
    width = height = 0;
    api.open();
    api.retro_set_environment(environment);
    api.retro_set_video_refresh(video);
    api.retro_set_audio_sample(audioSample);
    api.retro_set_audio_sample_batch(audioBatch);
    api.retro_set_input_poll(poll);
    api.retro_set_input_state(input);
    api.retro_init();
    retro_game_info game{};
    game.path = contentUtf8.c_str();
    if (!api.retro_load_game(&game)) {
        api.retro_deinit();
        api.close();
        throw std::runtime_error("DOSBox Pure could not open the imported game");
    }
    running = true;
    retro_system_av_info av{};
    api.retro_get_system_av_info(&av);
    fps = av.timing.fps;
    sampleRate = unsigned(av.timing.sample_rate);
    nextFrame = clockMilliseconds();
    autosave = nextFrame+3000;
    if (resume) {
        try { api.retro_run(); load(L"suspend.bin"); }
        catch (...) { close(false); throw; }
    }
}
void Emulator::close(bool checkpoint) {
    if (!running) return;
    if (checkpoint) save(L"suspend.bin");
    if (audio) {
        waveOutReset(audio);
        for (auto& chunk : chunks) if (chunk.header.dwFlags & WHDR_PREPARED) {
            waveOutUnprepareHeader(audio,&chunk.header,sizeof(chunk.header));
            chunk.header = {};
        }
        waveOutClose(audio);
        audio = nullptr;
    }
    api.retro_unload_game();
    api.retro_deinit();
    api.close();
    running = false;
    guestKey = nullptr;
    seenPointer = button = padButton = false;
    dx = dy = stickX = stickY = 0;
    previousButtons = 0;
    samples.clear();
}
void Emulator::save(const wchar_t* name) {
    const auto size = api.retro_serialize_size();
    if (!running || !size || size > 128*1024*1024) throw std::runtime_error("Emulator save is unavailable");
    std::vector<char> bytes(size);
    if (!api.retro_serialize(bytes.data(),bytes.size())) throw std::runtime_error("Emulator could not save current state");
    auto destination = directory / name;
    auto temporary = destination;
    temporary += L".tmp";
    std::ofstream out(temporary,std::ios::binary|std::ios::trunc);
    out.write(bytes.data(),bytes.size());
    out.close();
    if (!out || !MoveFileExW(temporary.c_str(),destination.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
        throw std::runtime_error("Could not commit emulator save");
}
void Emulator::load(const wchar_t* name) {
    const auto path = directory / name;
    const auto count = std::filesystem::file_size(path);
    if (!running || count == 0 || count > 128*1024*1024) throw std::runtime_error("Invalid emulator save");
    std::vector<char> bytes(static_cast<size_t>(count));
    std::ifstream in(path,std::ios::binary);
    in.read(bytes.data(),bytes.size());
    if (!in || !api.retro_unserialize(bytes.data(),bytes.size())) throw std::runtime_error("Emulator rejected the save");
}
double Emulator::clockMilliseconds() {
    using namespace std::chrono;
    return duration<double,std::milli>(steady_clock::now().time_since_epoch()).count();
}
void Emulator::resumeTiming() {
    nextFrame = clockMilliseconds();
    seenPointer = false;
    dx = dy = 0;
}
void Emulator::update(double now) {
    if (!running || now < nextFrame) return;
    const double period = 1000/std::clamp(fps,10.0,240.0);
    for (int frame=0; frame<2 && now>=nextFrame; ++frame) {
        api.retro_run();
        dx = dy = 0;
        nextFrame += period;
    }
    if (now>=nextFrame) nextFrame = now+period;
    playAudio();
    if (now>=autosave) {
        autosave = now+30000;
        try { save(L"suspend.bin"); } catch (const std::exception& e) { autosave=now+3000; OutputDebugStringA(e.what()); }
    }
}
bool Emulator::hasVideo() const { return width != 0 && height != 0; }
uint64_t Emulator::videoRevision() const { return videoSerial; }
void Emulator::blit(HDC dc,int x,int y,int displayWidth,int displayHeight) {
    if (!hasVideo() || displayWidth<=0 || displayHeight<=0) return;
    BITMAPINFO format{};
    format.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    format.bmiHeader.biWidth=LONG(width);
    format.bmiHeader.biHeight=-LONG(height);
    format.bmiHeader.biPlanes=1;
    format.bmiHeader.biBitCount=32;
    SetStretchBltMode(dc,COLORONCOLOR);
    StretchDIBits(dc,x,y,displayWidth,displayHeight,0,0,int(width),int(height),
        pixels.data(),&format,DIB_RGB_COLORS,SRCCOPY);
}
void Emulator::key(unsigned key,bool down) {
    const unsigned mapped = mapKey(key);
    if (guestKey && mapped != RETROK_UNKNOWN)
        guestKey(down,mapped,down && mapped < 128 ? mapped : 0,0);
}
void Emulator::pointer(int x,int y) {
    if (seenPointer) { dx += x-prevX; dy += y-prevY; }
    seenPointer = true;
    prevX = x;
    prevY = y;
}
void Emulator::click(bool down) { button = down; }
void Emulator::gamepad(unsigned buttons,short x,short y,const std::array<int, 6>& mapping) {
    constexpr unsigned available[] = {XINPUT_GAMEPAD_A,XINPUT_GAMEPAD_B,XINPUT_GAMEPAD_X,XINPUT_GAMEPAD_Y,
        XINPUT_GAMEPAD_LEFT_SHOULDER,XINPUT_GAMEPAD_RIGHT_SHOULDER,XINPUT_GAMEPAD_BACK};
    constexpr unsigned guestActions[] = {0,'X',VK_SHIFT,'C',VK_SPACE};
    for (size_t i=1;i<std::size(guestActions);++i) {
        const unsigned mask=available[mapping[i]];
        if ((buttons^previousButtons)&mask) key(guestActions[i],(buttons&mask)!=0);
    }
    constexpr unsigned buttonsToKeys[][2] = {
        {XINPUT_GAMEPAD_START,VK_ESCAPE},{XINPUT_GAMEPAD_DPAD_UP,VK_UP},{XINPUT_GAMEPAD_DPAD_DOWN,VK_DOWN},
        {XINPUT_GAMEPAD_DPAD_LEFT,VK_LEFT},{XINPUT_GAMEPAD_DPAD_RIGHT,VK_RIGHT}};
    for (const auto& entry : buttonsToKeys)
        if ((buttons ^ previousButtons) & entry[0]) key(entry[1], (buttons & entry[0]) != 0);
    previousButtons = buttons;
    padButton = (buttons & available[mapping[5]]) != 0;
    stickX = std::abs(int(x)) > 7800 ? x/1800 : 0;
    stickY = std::abs(int(y)) > 7800 ? -y/1800 : 0;
}
