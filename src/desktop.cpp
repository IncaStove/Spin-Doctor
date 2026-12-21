// SPDX-License-Identifier: GPL-2.0-or-later
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <commctrl.h>
#include <gdiplus.h>
#include <xinput.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <random>
#include <cwctype>
#include "board_art.hpp"
#include "run.hpp"
#include "trap_boards.hpp"
#include <shlwapi.h>
#include "emulator.hpp"

using namespace Gdiplus;
namespace fs = std::filesystem;
namespace {
constexpr uint32_t ink = 0xff000000, accent = 0xff82e1c8, ivory = 0xffffffff;
constexpr uint32_t gold = 0xffffe4a0, parchment = 0xfff6ebce, brass = 0xff987437;
constexpr int appIconResource = 102;
constexpr wchar_t runFilter[] = L"Spin Doctor run\0*.spinrun\0All files\0*.*\0";
constexpr int padCodes[] = {XINPUT_GAMEPAD_A, XINPUT_GAMEPAD_B, XINPUT_GAMEPAD_X, XINPUT_GAMEPAD_Y,
    XINPUT_GAMEPAD_LEFT_SHOULDER, XINPUT_GAMEPAD_RIGHT_SHOULDER, XINPUT_GAMEPAD_BACK};
constexpr const wchar_t* padNames[] = {L"A", L"B", L"X", L"Y", L"LB", L"RB", L"View"};
constexpr const wchar_t* actions[] = {L"", L"Swing", L"Flip", L"Bounce", L"Reverse", L"Power"};
enum class Page { Home, Editions, Mode, Seed, RunFiles, Loading, Briefing, Play, Pause, Shop, Parts, Result, Controls, Custom, Emulation, GuestRunning };
const RectF seedFrame(310, 125, 380, 48);

void roundBox(GraphicsPath& path, const RectF& r, float radius) {
    const float d = 2 * radius;
    path.AddArc(r.X,r.Y,d,d,180,90);
    path.AddArc(r.GetRight()-d,r.Y,d,d,270,90);
    path.AddArc(r.GetRight()-d,r.GetBottom()-d,d,d,0,90);
    path.AddArc(r.X,r.GetBottom()-d,d,d,90,90);
    path.CloseFigure();
}

struct Viewport {
    float scale, left, top;
    Viewport(int width, int height) : scale(std::min(width/1000.f,height/600.f)),
        left((width-1000*scale)/2), top((height-600*scale)/2) {}
};

std::wstring wide(std::string_view value) {
    std::wstring result(MultiByteToWideChar(CP_UTF8, 0, value.data(), int(value.size()), nullptr, 0), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, value.data(), int(value.size()), result.data(), int(result.size()));
    return result;
}
fs::path choose(HWND owner, const wchar_t* filter, bool write = false, const wchar_t* title = nullptr) {
    wchar_t name[32768]{};
    OPENFILENAMEW dlg{};
    dlg.lStructSize = sizeof(dlg);
    dlg.hwndOwner = owner;
    dlg.lpstrFilter = filter;
    dlg.lpstrTitle = title;
    dlg.lpstrFile = name;
    dlg.nMaxFile = DWORD(std::size(name));
    dlg.lpstrDefExt = write ? L"spinrun" : nullptr;
    dlg.Flags = OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | OFN_EXPLORER | (write ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    return (write ? GetSaveFileNameW(&dlg) : GetOpenFileNameW(&dlg)) ? fs::path(name) : fs::path{};
}
void writeRun(const fs::path& destination, const Run& value) {
    auto temporary = destination;
    temporary += L".tmp";
    std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
    value.write(out);
    out.close();
    if (!out || !MoveFileExW(temporary.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        throw std::runtime_error("Could not commit run save");
}
struct Painter : BoardArt::Surface {
    Graphics& g;
    explicit Painter(Graphics& graphics) : g(graphics) {}
    void line(float x, float y, float ex, float ey, float width, uint32_t color) override {
        Pen p(Color(color), width);
        p.SetStartCap(LineCapRound);
        p.SetEndCap(LineCapRound);
        g.DrawLine(&p, x, y, ex, ey);
    }
    void disc(float x, float y, float radius, uint32_t color) override {
        SolidBrush b{Color(color)};
        g.FillEllipse(&b, x-radius, y-radius, 2*radius, 2*radius);
    }
    void ring(float x, float y, float radius, float width, uint32_t color) override {
        Pen p(Color(color), width);
        g.DrawEllipse(&p, x-radius, y-radius, 2*radius, 2*radius);
    }
    void fill(RectF r, uint32_t color) {
        SolidBrush b{Color(color)};
        g.FillRectangle(&b, r);
    }
    void text(const std::wstring& value, RectF r, float size, uint32_t color, bool bold = false,
              StringAlignment alignment = StringAlignmentCenter, const wchar_t* family = L"Segoe UI") {
        Font font(family, size, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
        StringFormat format;
        format.SetAlignment(alignment);
        format.SetLineAlignment(StringAlignmentCenter);
        SolidBrush b{Color(color)};
        g.DrawString(value.c_str(), int(value.size()), &font, r, &format, &b);
    }
};

void drawMenuFrame(Graphics& g, int w, int h, float scale) {
    Pen line(Color(0xff866936),2*scale), fine(Color(0xff4e3a1c),scale);
    for (int d : {10,18}) g.DrawRectangle(d==10?&line:&fine,d*scale,d*scale,w-2*d*scale,h-2*d*scale);
    SolidBrush metal{Color(brass)};
    for (float x : {10*scale,w-10*scale}) for (float y : {10*scale,h-10*scale})
        g.FillEllipse(&metal,x-4*scale,y-4*scale,8*scale,8*scale);
}

struct Button {
    RectF area;
    std::wstring title;
    std::function<void()> click;
    int sprite=-1;
};

// Cache the guest window's chrome and composite fresh guest frames into the
// same device context. GDI copies the finished client area in one operation.
struct GuestSurface {
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ original = nullptr;
    int width = 0, height = 0;
    int selection = -1;
    bool video = false;
    uint64_t revision = 0;
    std::wstring status;

    ~GuestSurface() {
        if (bitmap) {
            SelectObject(dc,original);
            DeleteObject(bitmap);
        }
        if (dc) DeleteDC(dc);
    }

    bool resize(HDC target,int w,int h) {
        if (!dc) dc=CreateCompatibleDC(target);
        if (!dc) return false;
        HBITMAP next=CreateCompatibleBitmap(target,w,h);
        if (!next) return false;
        HGDIOBJ previous=SelectObject(dc,next);
        if (!previous || previous==HGDI_ERROR) {
            DeleteObject(next);
            return false;
        }
        if (bitmap) DeleteObject(bitmap);
        else original=previous;
        bitmap=next;
        width=w;
        height=h;
        selection=-1;
        return true;
    }
};

struct App {
    HWND window = nullptr;
    Page page = Page::Home, returnPage = Page::Home;
    fs::path data;
    std::optional<Run> run;
    std::optional<BoardSession> board;
    std::future<BoardSession> work;
    std::vector<Button> buttons;
    std::array<int, 6> keys{0, 'Z', 'X', 'C', VK_SPACE, 'V'}, pads{0, 0, 2, 1, 3, 5};
    std::array<bool, 6> keyDown{}, padDown{}, held{};
    std::array<int64_t, 4> best{};
    int mode = EMB, bosses = 0, completed = 0, selected = 0, binding = 0, mask = 0;
    std::array<int,5> tempos{-1,-1,-1,-1,-1};
    bool padBinding = false, fullscreen = false, cleared = false, authored = false;
    DWORD previousPad = 0;
    uint64_t pausedAt = 0;
    WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
    std::wstring status;
    std::wstring seedText;
    IStream* artworkStream = nullptr;
    std::unique_ptr<Image> artwork;
    Emulator emu;
    GuestSurface guestSurface;
    bool movingGuest = false;
    HANDLE guestProcess = nullptr, guestJob = nullptr;
    int guestEdition = -1;
    bool resumeGuest = false;
    bool guestLaunching = false;
    ULONGLONG guestStarted = 0;

    void releaseGuestHandles() {
        if (guestProcess) CloseHandle(guestProcess);
        if (guestJob) CloseHandle(guestJob);
        guestProcess = guestJob = nullptr;
    }

    void startGuest(int edition, bool resume) {
        if (guestProcess) { open(Page::GuestRunning); return; }
        wchar_t path[32768]{};
        DWORD length = GetModuleFileNameW(nullptr, path, DWORD(std::size(path)));
        if (!length || length >= std::size(path)) throw std::runtime_error("Can't locate SpinDoctor.exe");
        std::wstring command = L"\"" + std::wstring(path) + L"\" --guest "
            + (edition ? L"clockwerx" : L"ultimate") + (resume ? L" continue" : L" play");

        // A blocked DOSBox call can hang the guest window. The launcher remains
        // in a separate process and controls the lifetime of that session.
        guestJob = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        if (!guestJob || !SetInformationJobObject(guestJob, JobObjectExtendedLimitInformation, &limits, sizeof(limits))
            || !CreateProcessW(path, command.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED,
                               nullptr, nullptr, &startup, &process)) {
            releaseGuestHandles();
            throw std::runtime_error("Couldn't start the emulator process");
        }
        if (!AssignProcessToJobObject(guestJob, process.hProcess) || ResumeThread(process.hThread) == DWORD(-1)) {
            TerminateProcess(process.hProcess, 1);
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            releaseGuestHandles();
            throw std::runtime_error("Couldn't isolate the emulator process");
        }
        CloseHandle(process.hThread);
        guestProcess = process.hProcess;
        guestEdition = edition;
        resumeGuest = resume;
        guestStarted = GetTickCount64();
        open(Page::GuestRunning);
    }

    bool stopGuest() {
        if (!guestProcess || WaitForSingleObject(guestProcess, 0) == WAIT_OBJECT_0) return true;
        if (MessageBoxW(window, L"Close the emulator? Existing saves and imports are kept. Progress since the last save can be lost.",
            L"Close frozen session", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return false;
        if (!TerminateProcess(guestProcess, 0) && WaitForSingleObject(guestProcess, 0) != WAIT_OBJECT_0)
            throw std::runtime_error("Couldn't close the emulator process");
        return true;
    }

    void copyGuestDiagnostics() {
        std::wstring report = L"Spin Doctor Windows x64 2.4.12\r\n";
        report += guestEdition ? L"ClockWerx" : L"Ultimate Spin Doctor";
        report += resumeGuest ? L"\r\nStart: Continue" : L"\r\nStart: Play";
        report += L"\r\nSession age: " + std::to_wstring(GetTickCount64() - guestStarted) + L" ms";
        auto memory = GlobalAlloc(GMEM_MOVEABLE, (report.size()+1)*sizeof(wchar_t));
        if (!memory) throw std::runtime_error("Couldn't copy diagnostics");
        auto buffer = static_cast<wchar_t*>(GlobalLock(memory));
        if (!buffer) { GlobalFree(memory); throw std::runtime_error("Couldn't copy diagnostics"); }
        std::copy_n(report.c_str(),report.size()+1,buffer);
        GlobalUnlock(memory);
        if (!OpenClipboard(window)) { GlobalFree(memory); throw std::runtime_error("Clipboard is busy"); }
        bool copied = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory);
        CloseClipboard();
        if (!copied) { GlobalFree(memory); throw std::runtime_error("Couldn't copy diagnostics"); }
        status = L"Diagnostics copied.";
    }
    App() {
        wchar_t path[32768]{};
        GetModuleFileNameW(nullptr, path, DWORD(std::size(path)));
        data = fs::path(path).parent_path() / L"Personal-data";
        fs::create_directories(data);
        std::ifstream progress(data / L"progress.txt");
        progress >> bosses >> completed;
        for (auto& item : best) progress >> item;
        for (auto& tempo : tempos) {
            int saved;
            if (progress >> saved) tempo=std::clamp(saved,-1,2);
        }
        std::ifstream controls(data / L"controls.txt");
        for (int i = 1; i < 6; ++i) {
            int key, pad;
            if (controls >> key >> pad && key > 0 && key <= 255 && pad >= 0 && pad < int(std::size(padCodes))) {
                keys[i] = key;
                pads[i] = pad;
            }
        }
        if (keys[4]=='V' && keys[5]==VK_SPACE) std::swap(keys[4],keys[5]);
        const auto resource=FindResourceW(nullptr,MAKEINTRESOURCEW(101),RT_RCDATA);
        if (resource) {
            const auto bytes=static_cast<const BYTE*>(LockResource(LoadResource(nullptr,resource)));
            artworkStream=SHCreateMemStream(bytes,SizeofResource(nullptr,resource));
            if (artworkStream) artwork.reset(Image::FromStream(artworkStream));
        }
    }
    ~App() {
        releaseGuestHandles();
        artwork.reset();
        if (artworkStream) artworkStream->Release();
    }
    fs::path slot() const { return data / (L"mode-" + std::to_wstring(mode) + L".spinrun"); }
    void save() {
        if (run && mode != HARD) writeRun(slot(), *run);
    }
    void saveProgress() {
        std::ofstream out(data / L"progress.txt");
        out << bosses << ' ' << completed;
        for (auto value : best) out << ' ' << value;
        for (int tempo : tempos) out << ' ' << tempo;
    }
    int activeTempo() const {
        const int configured=tempos[authored ? 4 : mode];
        return configured>=0 ? configured : authored ? 0 : mode==MASTER && run && run->mode==MASTER ? run->difficulty : 1;
    }
    const wchar_t* tempoText() const {
        return std::array{L"Speed · Slow", L"Speed · Normal", L"Speed · Fast"}[activeTempo()];
    }
    void cycleTempo() {
        tempos[authored ? 4 : mode]=(activeTempo()+1)%3;
        if (board) board->tempo=activeTempo();
        saveProgress();
        build();
    }
    void clearInput() {
        keyDown.fill(false);
        padDown.fill(false);
        held.fill(false);
    }
    void seedCharacter(wchar_t character) {
        if (character == L'\b') {
            if (!seedText.empty()) seedText.pop_back();
        } else if (seedText.size() < 20 && ((character >= L'0' && character <= L'9') ||
                   (seedText.empty() && (character == L'-' || character == L'+')))) {
            seedText += character;
        } else return;
        status.clear();
        InvalidateRect(window, nullptr, FALSE);
    }
    int64_t typedSeed(const std::wstring& text) {
        size_t end = 0;
        if (!text.empty()) {
            try {
                const auto value = std::stoll(text, &end);
                if (end == text.size()) return value;
            } catch (const std::logic_error&) {}
        }
        throw std::runtime_error("Enter a whole number from -9223372036854775808 to 9223372036854775807.");
    }
    void pasteSeed() {
        if (!OpenClipboard(window)) throw std::runtime_error("Clipboard is busy.");
        std::wstring candidate;
        if (auto memory = GetClipboardData(CF_UNICODETEXT)) {
            if (const auto* text = static_cast<const wchar_t*>(GlobalLock(memory))) {
                const auto length = std::min<size_t>(GlobalSize(memory)/sizeof(wchar_t), 1024);
                candidate.assign(text, std::find(text, text+length, L'\0'));
                GlobalUnlock(memory);
            }
        }
        CloseClipboard();
        while (!candidate.empty() && std::iswspace(candidate.back())) candidate.pop_back();
        seedText = std::to_wstring(typedSeed(candidate));
    }
    void open(Page target) {
        if (target == Page::Seed) seedText.clear();
        if (page == Page::Seed) status.clear();
        page = target;
        selected = 0;
        clearInput();
        build();
    }
    void start() {
        board.reset();
        work = std::async(std::launch::async, [snapshot = *run] { return BoardSession(snapshot); });
        open(Page::Loading);
    }
    void newRun(int stage = 0, std::optional<int64_t> requestedSeed = {}) {
        if (mode != HARD && fs::exists(slot()) && MessageBoxW(window, L"Replace the existing run?",
            L"New run", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
        int64_t seed;
        if (requestedSeed) seed = *requestedSeed;
        else {
            std::random_device random;
            seed = static_cast<int64_t>((uint64_t(random()) << 32) | random());
        }
        run = Run{mode, seed, stage};
        run->authored = authored;
        run->twists = mask;
        run->difficulty = mode==MASTER ? activeTempo() : 1;
        save();
        start();
    }
    void load(const fs::path& path) {
        std::ifstream input(path, std::ios::binary);
        auto imported = Run::read(input, mode);
        input.close();
        if (imported.columns != SpinGrid::WIDTH || imported.rows != SpinGrid::HEIGHT)
            status = L"Run restored. The port regenerates the board on a 12 × 5 field.";
        run = imported;
        bosses = std::max(bosses, run->bosses());
        save();
        saveProgress();
        if (run->standalone && run->lives == 0) open(Page::Result);
        else if (run->state == SHOP) open(Page::Shop);
        else start();
    }
    void exportFile() {
        const auto target = choose(window, runFilter, true);
        if (target.empty()) return;
        if (page == Page::RunFiles) {
            std::ifstream input(slot(), std::ios::binary);
            writeRun(target, Run::read(input, mode));
        } else writeRun(target, *run);
    }
    void importRun() {
        if (fs::exists(slot()) && MessageBoxW(window, L"Replace the existing save if the file is valid?",
            L"Import run", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
        const auto file = choose(window, runFilter);
        if (!file.empty()) load(file);
    }
    void pause() {
        if (page != Page::Play) return;
        pausedAt = GetTickCount64();
        open(Page::Pause);
    }
    void begin() {
        const auto now = GetTickCount64();
        board->resume(now, page == Page::Pause ? pausedAt : now);
        open(Page::Play);
    }
    void finish() {
        if (page != Page::Play) return;
        if (board->lost && GetTickCount64()-board->lostAt<450) return;
        if (board->lifeCell >= 0 && SpinGrid::cell(board->position)==board->lifeCell && run->lives < 5) {
            run->claimLife();
            board->lifeCell = -1;
            save();
        }
        if (!board->lost && !board->cleared) return;
        cleared = board->cleared;
        run->boardActions |= board->usedActions & 15;
        run->boardHit |= board->rescued || board->lost;
        if (cleared) {
            const int bonus = board->grid.bonusCount(board->visited);
            const auto gain=run->clear(board->ticks, bonus, board->item, bonus, int(board->visited.count()));
            best[mode] = std::max(best[mode], run->score);
            bosses = std::max(bosses, run->bosses());
            if (mode == HARD && !run->authored) completed |= 1 << run->stage;
            saveProgress();
            if (mode == ENDLESS || mode == MASTER) {
                status=L"+"+std::to_wstring(gain)+L" points  ·  Score "+std::to_wstring(run->score);
                run->next();
                save();
                start();
                return;
            }
            save();
        }
        if (!cleared && run->standalone && mode != HARD) {
            run->lives = std::max(0,run->lives-1);
            run->item = board->item;
            save();
        }
        open(cleared && mode == EMB ? Page::Shop : Page::Result);
    }
    void flipWindow() {
        if (!fullscreen) {
            GetWindowPlacement(window, &placement);
            MONITORINFO monitor{sizeof(MONITORINFO)};
            GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor);
            const auto r = monitor.rcMonitor;
            SetWindowLongPtrW(window, GWL_STYLE, WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN);
            SetWindowPos(window, HWND_TOP, r.left, r.top, r.right-r.left, r.bottom-r.top, SWP_FRAMECHANGED);
        } else {
            SetWindowLongPtrW(window, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_CLIPCHILDREN);
            SetWindowPlacement(window, &placement);
            SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
        }
        fullscreen = !fullscreen;
    }
    void add(float x, float y, float width, std::wstring title, std::function<void()> click) {
        buttons.push_back({RectF(x, y, width, 42), std::move(title), std::move(click)});
    }
    void menu(float y, std::wstring title, std::function<void()> click) {
        add(310, y, 380, std::move(title), std::move(click));
    }
    void build();
    void navigate(int key) {
        int n=int(buttons.size());
        if(!n) return;
        InvalidateRect(window,nullptr,FALSE);
        int delta=(key==VK_UP || key==VK_LEFT)?-1:1;
        if((page==Page::Home || page==Page::Seed) && (key==VK_UP || key==VK_DOWN)) {
            const auto& here=buttons[selected].area;
            float best=1e9f;
            int to=-1;
            for(int i=0;i<n;i++) {
                const auto& r=buttons[i].area;
                float dy=(r.Y-here.Y)*delta;
                if(!buttons[i].click || dy<=0) continue;
                float cost=dy*10+std::abs(r.X+r.Width/2-here.X-here.Width/2);
                if(cost<best){best=cost;to=i;}
            }
            if(to>=0){selected=to;return;}
        }
        for(int i=0;i<n;i++) {
            selected=(selected+n+delta)%n;
            if(buttons[selected].click)break;
        }
    }
    float homeScale(int w,int h) const { return std::min(w/1536.f,h/684.f); }
    static constexpr int tiles[][4]={
        {0,1260,944,93},{0,1356,944,93},{0,1452,468,93},{477,1452,468,93},
        {0,1548,468,93},{477,1548,468,93},{0,1644,468,76},{477,1644,468,76},
        {0,1728,468,93}
    };
    void sprite(Graphics& g, RectF dest, int x, int y, int width, int height, bool dim=false) {
        if (!artwork) return;
        g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        g.SetPixelOffsetMode(PixelOffsetModeHalf);
        ImageAttributes attributes;
        attributes.SetWrapMode(WrapModeTileFlipXY);
        if (dim) {
            ColorMatrix m={{{.58f,0,0,0,0},{0,.58f,0,0,0},{0,0,.58f,0,0},{0,0,0,1,0},{0,0,0,0,1}}};
            attributes.SetColorMatrix(&m);
        }
        g.DrawImage(artwork.get(),dest,REAL(x),REAL(y),REAL(width),REAL(height),UnitPixel,&attributes);
    }
    void drawMenuBackground(Graphics& g, int w, int h) {
        g.Clear(Color(0xff0b0704));
        float bg=std::max(w/1536.f,h/1024.f);
        sprite(g,RectF((w-1536*bg)/2,(h-1024*bg)/2,1536*bg,1024*bg),0,0,1536,1024);
        drawMenuFrame(g,w,h,homeScale(w,h));
    }
    void drawHome(Graphics& g,int w,int h) {
        drawMenuBackground(g,w,h);
        float scale=homeScale(w,h);
        g.TranslateTransform((w-1536*scale)/2,(h-684*scale)/2);
        g.ScaleTransform(scale,scale);
        sprite(g,RectF(158,181,336,286),1000,1028,336,286);
        for(int i=0;i<int(buttons.size());++i) {
            auto& b=buttons[i];auto t=tiles[b.sprite];
            sprite(g,b.area,t[0],t[1],t[2],t[3],!b.click && b.sprite==1);
            if(selected==i && b.click) {
                Pen p(Color(gold),2.7f);
                GraphicsPath box;auto r=b.area;r.Inflate(-4,-4);
                roundBox(box,r,9);
                g.DrawPath(&p,&box);
            }
        }
        if(!status.empty()) Painter(g).text(status,RectF(160,598,1216,50),23,0xfff5dfa4);
    }
    void render(HDC dc, int width, int height);
    void renderChrome(HDC dc, int width, int height);
    void command(int index) {
        if (index < 0 || index >= int(buttons.size()) || !buttons[index].click) return;
        auto click = buttons[index].click;
        status.clear();
        InvalidateRect(window,nullptr,FALSE);
        try { click(); } catch (const std::exception& error) { status = wide(error.what()); }
    }
    void bindings() {
        std::ofstream out(data / L"controls.txt");
        for (int i = 1; i < 6; ++i) out << keys[i] << ' ' << pads[i] << '\n';
        binding = 0;
        build();
    }
    void action(int id, bool down, std::array<bool, 6>& device) {
        if (page != Page::Play) return;
        const bool before = held[id];
        device[id] = down;
        held[id] = keyDown[id] || padDown[id];
        if (!before && held[id]) { board->press(id, GetTickCount64()); finish(); }
    }
    void back() {
        if (page == Page::Play) pause();
        else if (page == Page::Pause) begin();
        else if (page == Page::Seed || page == Page::RunFiles) open(Page::Mode);
        else if (page == Page::Controls) { binding = 0; open(returnPage); }
        else if (page != Page::Loading && page != Page::Emulation && page != Page::GuestRunning) open(Page::Home);
    }
    void key(int key, bool down, bool repeat) {
        if (down && !repeat && key == VK_F11) { flipWindow(); return; }
        if (binding && !padBinding && down && !repeat) {
            if (key != VK_ESCAPE && key != VK_F11) {
                for (int i = 1; i < 6; ++i) if (keys[i] == key) std::swap(keys[i], keys[binding]);
                keys[binding] = key;
            }
            bindings();
            return;
        }
        if (page == Page::Emulation) {
            constexpr unsigned guestActions[] = {0,'X',VK_SHIFT,'C',VK_SPACE};
            if (GetKeyState(VK_CONTROL)>=0) for (int i=1;i<=4;++i) if (keys[i]==key) {
                emu.key(guestActions[i],down);
                return;
            }
            emu.key(key,down);
            return;
        }
        if (down && !repeat && key == VK_ESCAPE) { back(); return; }
        if (page == Page::Seed && down) {
            if (key == VK_DELETE) {
                seedText.clear();
                status.clear();
                InvalidateRect(window,nullptr,FALSE);
                return;
            }
            if (key == 'V' && GetKeyState(VK_CONTROL) < 0) {
                if (!repeat) {
                    pasteSeed();
                    status.clear();
                    selected = 0;
                    InvalidateRect(window,nullptr,FALSE);
                }
                return;
            }
        }
        if (page == Page::Play) {
            if (!repeat) for (int i = 1; i < 6; ++i) if (keys[i] == key) action(i, down, keyDown);
        } else if (down && !buttons.empty()) {
            if (key == VK_TAB) navigate(GetKeyState(VK_SHIFT) < 0 ? VK_LEFT : VK_TAB);
            else if (key==VK_UP||key==VK_DOWN||key==VK_LEFT||key==VK_RIGHT) navigate(key);
            if (!repeat && key == VK_RETURN) command(selected);
        }
    }
    void pad() {
        XINPUT_STATE state{};
        const DWORD current = XInputGetState(0, &state) == ERROR_SUCCESS ? state.Gamepad.wButtons : 0;
        const DWORD pressed = current & ~previousPad;
        previousPad = current;
        if (binding && padBinding) {
            for (int p = 0; p < int(std::size(padCodes)); ++p) if (pressed & padCodes[p]) {
                for (int i = 1; i < 6; ++i) if (pads[i] == p) std::swap(pads[i], pads[binding]);
                pads[binding] = p;
                bindings();
                return;
            }
        }
        if (page == Page::Emulation) { emu.gamepad(current,state.Gamepad.sThumbLX,state.Gamepad.sThumbLY,pads); return; }
        if (page == Page::Play) {
            for (int i = 1; i < 6; ++i) action(i, (current & padCodes[pads[i]]) != 0, padDown);
            if (pressed & XINPUT_GAMEPAD_START) pause();
        } else if (!buttons.empty()) {
            if(pressed&XINPUT_GAMEPAD_DPAD_UP)navigate(VK_UP);
            if(pressed&XINPUT_GAMEPAD_DPAD_DOWN)navigate(VK_DOWN);
            if(pressed&XINPUT_GAMEPAD_DPAD_LEFT)navigate(VK_LEFT);
            if(pressed&XINPUT_GAMEPAD_DPAD_RIGHT)navigate(VK_RIGHT);
            if (pressed & XINPUT_GAMEPAD_A) command(selected);
            if (pressed & XINPUT_GAMEPAD_START) back();
        }
    }
    void mouse(int x, int y, bool down) {
        RECT size{};
        GetClientRect(window, &size);
        if (!size.right || !size.bottom) return;
        Viewport view(size.right,size.bottom);
        if(page==Page::Home){
            view.scale=homeScale(size.right,size.bottom);
            view.left=(size.right-1536*view.scale)/2;view.top=(size.bottom-684*view.scale)/2;
        }
        if (down) for (int i = 0; i < int(buttons.size()); ++i) {
            if (!buttons[i].click || !buttons[i].area.Contains((x-view.left)/view.scale,(y-view.top)/view.scale)) continue;
            selected = i;
            command(i);
            return;
        }
        if (page == Page::Emulation) emu.click(down);
    }
    void tick() {
        if (guestLaunching) {
            guestLaunching = false;
            auto folder = data / (guestEdition ? L"ClockWerx" : L"Ultimate");
            try {
                emu.open(folder, resumeGuest);
            } catch (const std::exception& error) {
                MessageBoxW(window, wide(error.what()).c_str(), L"Couldn't start the original game", MB_OK | MB_ICONERROR);
                DestroyWindow(window);
            }
            return;
        }
        if (page == Page::GuestRunning && WaitForSingleObject(guestProcess, 0) == WAIT_OBJECT_0) {
            DWORD code = 0;
            GetExitCodeProcess(guestProcess, &code);
            releaseGuestHandles();
            open(Page::Home);
            if (code) status = L"The emulator closed unexpectedly. Choose Play to start fresh.";
            return;
        }
        const int before=selected;
        if (GetForegroundWindow() == window) pad();
        if (page == Page::Loading && work.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            board = work.get();
            board->tempo=activeTempo();
            open(Page::Briefing);
        }
        if (page == Page::Play) { board->tick(GetTickCount64(), held); finish(); }
        const auto previousFrame = emu.videoRevision();
        if (page == Page::Emulation && !movingGuest) emu.update(Emulator::clockMilliseconds());
        if (selected != before || page == Page::Play || emu.videoRevision() != previousFrame)
            InvalidateRect(window, nullptr, FALSE);
    }

};

void App::build() {
    buttons.clear();
    auto home = [this] { open(Page::Home); };
    auto controls = [this] { returnPage = page; open(Page::Controls); };
    switch (page) {
    case Page::Home: {
        using Action=std::function<void()>;
        auto entry=[&](int tile,float x,float y,Action action){
            buttons.push_back({RectF(x,y,float(tiles[tile][2]),float(tiles[tile][3])),L"",action,tile});
        };
        auto challenge=[this](int choice){return [this,choice]{
            authored=false;mode=choice;mask=0;open(Page::Mode);
        };};
        auto ultimate=data/L"Ultimate";
        entry(0,492,94,[this,ultimate] {
            if(!fs::exists(ultimate/L"game.zip")){open(Page::Editions);return;}
            startGuest(0,false);
        });
        Action resume;
        if(fs::exists(ultimate/L"game.zip") && fs::exists(ultimate/L"suspend.bin"))
            resume=[this]{startGuest(0,true);};
        entry(1,492,197,resume);
        entry(2,492,300,challenge(EMB));
        entry(3,969,300,challenge(ENDLESS));
        entry(4,492,403,challenge(HARD));
        entry(bosses>=21?8:5,969,403,bosses>=21?Action(challenge(MASTER)):Action{});
        entry(6,492,507,[this]{open(Page::Editions);});
        entry(7,969,507,controls);
        break;
    }
    case Page::Editions:
        for (int i = 0; i < 2; ++i) {
            auto folder = data / (i ? L"ClockWerx" : L"Ultimate");
            const float y = 175 + i * 133.f;
            const bool ready = fs::exists(folder / L"game.zip");
            auto importer = [this, folder, i, ready](bool replaceRuntime) {
                const auto game = i ? choose(window, L"ClockWerx ZIP\0*.zip\0", false, L"Choose the ClockWerx game ZIP") :
                    choose(window, L"Ultimate Spin Doctor ISO\0*.iso\0Installed game ZIP\0*.zip\0All files\0*.*\0",
                           false, L"Choose the Ultimate Spin Doctor ISO");
                if (game.empty()) return;
                fs::path windows;
                if (i || !ready || replaceRuntime) {
                    windows = choose(window, L"Windows 3.1 runtime ZIP\0*.zip\0", false,
                        L"Choose win31_nonshell.zip for the Windows 3.1 runtime");
                    if (windows.empty()) return;
                }
                buildGameZip(game, windows, folder, i != 0);
                status = windows.empty() ? L"Game imported using the installed Windows runtime." : L"Game and Windows runtime imported.";
                build();
            };
            const wchar_t* title = i ? L"ClockWerx" : L"Ultimate Spin Doctor";
            if (ready) {
                add(310, y, 365, title, [this, i] { startGuest(i, false); });
                add(310, y+46, 175, i ? L"Import files" : L"Import ISO", [importer] { importer(false); });
                if (fs::exists(folder / L"suspend.bin"))
                    add(495, y+46, 180, L"Continue", [this, i] { startGuest(i, true); });
                if (!i) add(685, y+46, 200, L"Reimport ISO and runtime", [importer] { importer(true); });
            } else add(310, y, 365, i ? L"Import ClockWerx" : L"Import Ultimate Spin Doctor ISO",
                       [importer] { importer(false); });
        }
        menu(475,L"Back",home);
        break;
    case Page::Mode: {
        if (mode == HARD) {
            if(!authored) menu(423,L"Custom Levels",[this]{authored=true;open(Page::Mode);});
            const int count = authored ? int(std::size(trapBoards)) : int(std::size(Run::unlocks));
            for (int i = 0; i < count && (authored || bosses >= Run::unlocks[i]); ++i)
                add(130 + (i % 2)*380.f, 160 + (i / 2)*58.f, 360,
                    authored ? trapBoards[i].name : L"Hard Level " + std::to_wstring(i+1) +
                    ((completed & (1<<i)) ? L"  ✓" : L""), [this, i] { newRun(i); });
        } else {
            float y = 148;
            const bool saved = fs::exists(slot());
            menu(y, L"New run", [this] { newRun(); });
            menu(y+=54, L"Continue", [this] {
                if (fs::exists(slot())) load(slot());
                else importRun();
            });
            menu(y+=54, L"Enter seed", [this] { open(Page::Seed); });
            if (saved) menu(y+=54, L"Run files", [this] { open(Page::RunFiles); });
            if (mode == MASTER) menu(y+=54, L"Twists and speed", [this] { open(Page::Custom); });
        }
        menu(474,tempoText(),[this] { cycleTempo(); });
        add(65, 520, 180, L"Home", home);
        break;
    }
    case Page::RunFiles:
        menu(151,L"Import run",[this] { importRun(); });
        menu(205,L"Export saved run",[this] { exportFile(); });
        menu(259,L"Back",[this] { open(Page::Mode); });
        break;
    case Page::Seed:
        add(560,423,130,L"Start run",[this] { newRun(0, typedSeed(seedText)); });
        for (int i=0; i<9; ++i) {
            const wchar_t digit = wchar_t(L'1'+i);
            add(310+(i%3)*128.f,193+(i/3)*53.f,124,std::wstring(1,digit),[this,digit] { seedCharacter(digit); });
        }
        add(310,352,124,L"+ / −",[this] {
            if (!seedText.empty() && (seedText.front()==L'-' || seedText.front()==L'+'))
                seedText.erase(0,1);
            else if (seedText.size() < 20) seedText.insert(0,1,L'-');
        });
        add(438,352,124,L"0",[this] { seedCharacter(L'0'); });
        add(566,352,124,L"Backspace",[this] { seedCharacter(L'\b'); });
        add(440,423,110,L"Paste",[this] { pasteSeed(); });
        add(310,423,120,L"Back",[this] { open(Page::Mode); });
        break;
    case Page::Custom:
        for (int i = 0; i < 10; ++i)
            add(95 + (i % 2)*415.f, 135 + (i / 2)*55.f, 395,
                ((mask & (1<<i)) ? L"✓  " : L"") + wide(SpinGrid::BOSSES[i]), [this, i] {
                    const int next = mask ^ (1<<i);
                    if (SpinGrid::validModifiers(next)) mask = next;
                    else status = L"Choose up to three compatible twists.";
                    build();
                });
        menu(422,tempoText(),[this] { cycleTempo(); });
        menu(482, L"Done", [this] { open(Page::Mode); });
        break;
    case Page::Briefing:
        menu(454, L"Start", [this] { begin(); });
        menu(510, L"Home", home);
        break;
    case Page::Play:
        add(860,35,90,L"Menu",[this] { pause(); });
        break;
    case Page::Pause:
        menu(151, L"Resume", [this] { begin(); });
        menu(205, L"Restart board", [this] { start(); });
        if (mode != HARD) menu(259, L"Export .spinrun", [this] { exportFile(); });
        menu(313, L"Controls", controls);
        menu(367, L"Home", home);
        menu(421,tempoText(),[this] { cycleTempo(); });
        break;
    case Page::Shop: {
        int row = 0;
        for (const int id : run->offers())
            add(145, 164 + row++*88.f, 710, std::wstring(Run::names[id]) + L" · " + std::to_wstring(Run::cost[id]), [this,id] {
                if (run->buy(id)) { save(); status = std::wstring(Run::names[id]) + L" equipped."; }
                else status = L"One purchase per board. Check your points.";
            });
        menu(436, L"Next board", [this] { run->next(); save(); start(); });
        add(145, 502, 220, L"Export .spinrun", [this] { exportFile(); });
        add(635, 502, 220, L"Home", home);
        if (run->standalone) add(390,502,220,L"Parts",[this] { open(Page::Parts); });
        break;
    }
    case Page::Parts: {
        int row = 0;
        for (const int id : run->partOffers()) {
            const auto offer = std::wstring(Run::partNames[id]) + L" · " + std::to_wstring(run->partPrice(id));
            add(140,158+row++*83.f,720,offer,[this,id] {
                if (run->buyPart(id)) { save(); build(); }
                else status = L"Check available points, slots and part rank.";
            });
        }
        row = 0;
        for (int id=0;id<8;++id) if (run->parts[id]) {
            const std::wstring label = std::wstring(L"Sell ") + Run::partNames[id] + L" · Rank " + std::to_wstring(run->parts[id]);
            add(140+row++*245.f,352,230,label,[this,id] {
                if (run->sellPart(id)) { save(); build(); }
            });
        }
        menu(431,L"Reroll · "+std::to_wstring(run->rerollPrice()),[this] {
            if (run->reroll()) { save(); build(); }
            else status = L"Reroll unavailable.";
        });
        menu(485,L"Back to workshop",[this] { open(Page::Shop); });
        break;
    }
    case Page::Result:
        menu(245, mode == HARD ? L"Retry level" : !run->standalone ? L"Retry seed" :
             run->lives ? L"Retry board" : L"Continue from checkpoint", [this] {
            if (mode == HARD) {
                *run = Run{mode, run->seed, run->stage};
                run->authored = authored;
            }
            else if (!run->standalone) *run = run->retrySeed();
            else if (!run->lives) run->restoreCheckpoint();
            save();
            if (run->state == SHOP) open(Page::Shop);
            else start();
        });
        menu(305, L"Home", home);
        break;
    case Page::Controls:
        for (int i = 1; i < 6; ++i) {
            wchar_t keyName[50]{};
            GetKeyNameTextW(LONG(MapVirtualKeyW(keys[i], MAPVK_VK_TO_VSC) << 16), keyName, int(std::size(keyName)));
            const float y = 150 + (i-1)*57.f;
            add(310, y, 190, binding == i && !padBinding ? L"Press key…" : keyName,
                [this,i] { binding = i; padBinding = false; build(); });
            add(550, y, 190, binding == i && padBinding ? L"Press button…" : padNames[pads[i]],
                [this,i] { binding = i; padBinding = true; build(); });
        }
        menu(430, L"Toggle fullscreen", [this] { flipWindow(); });
        menu(480, L"Done", [this] { binding = 0; open(returnPage); });
        break;
    case Page::GuestRunning:
        menu(260,L"Copy diagnostics",[this]{copyGuestDiagnostics();});
        menu(320,L"Close frozen session",[this]{stopGuest();});
        break;
    case Page::Emulation:
        add(100, 550, 175, L"Home", [this] { emu.close(true); DestroyWindow(window); });
        add(300, 550, 175, L"Quick save", [this] { emu.save(L"quick.bin"); });
        add(500, 550, 175, L"Load quick save", [this] { emu.load(L"quick.bin"); });
        add(700, 550, 200, L"Fullscreen", [this] { flipWindow(); });
        break;
    default: break;
    }
    selected = buttons.empty() ? 0 : std::min(selected, int(buttons.size()) - 1);
    InvalidateRect(window, nullptr, FALSE);
}

void App::render(HDC dc, int width, int height) {
    if (width <= 0 || height <= 0) return;
    if (page != Page::Emulation) {
        renderChrome(dc,width,height);
        return;
    }
    auto& surface = guestSurface;
    if (movingGuest && surface.bitmap && (width != surface.width || height != surface.height)) {
        SetStretchBltMode(dc,COLORONCOLOR);
        StretchBlt(dc,0,0,width,height,surface.dc,0,0,surface.width,surface.height,SRCCOPY);
        return;
    }
    const Viewport view(width,height);
    auto drawVideo = [&](HDC target) {
        emu.blit(target,int(std::lround(view.left+150*view.scale)),
            int(std::lround(view.top+2.5f*view.scale)),
            int(std::lround(700*view.scale)),int(std::lround(525*view.scale)));
    };
    if ((width!=surface.width || height!=surface.height) && !surface.resize(dc,width,height)) {
        renderChrome(dc,width,height);
        if (emu.hasVideo()) drawVideo(dc);
        return;
    }
    const bool hasVideo=emu.hasVideo();
    const bool rebuild=surface.selection!=selected || surface.status!=status || surface.video!=hasVideo;
    if (rebuild) {
        renderChrome(surface.dc,width,height);
        surface.selection=selected;
        surface.status=status;
        surface.video=hasVideo;
    }
    if (hasVideo && (rebuild || surface.revision!=emu.videoRevision())) {
        drawVideo(surface.dc);
        surface.revision=emu.videoRevision();
    }
    BitBlt(dc,0,0,width,height,surface.dc,0,0,SRCCOPY);
}

void App::renderChrome(HDC dc, int width, int height) {
    Bitmap frame(width, height, PixelFormat32bppPARGB);
    Graphics graphics(&frame);
    const Viewport view(width,height);
    graphics.SetSmoothingMode(SmoothingModeAntiAlias);
    if(page==Page::Home){
        drawHome(graphics,width,height);
        Graphics output(dc);output.DrawImage(&frame,0,0,width,height);return;
    }
    const bool menuPage = page != Page::Play && page != Page::Emulation;
    if (menuPage) drawMenuBackground(graphics,width,height);
    else graphics.Clear(Color(0xff080b0c));
    graphics.TranslateTransform(view.left,view.top);
    graphics.ScaleTransform(view.scale,view.scale);
    graphics.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    Painter p(graphics);
    if (!menuPage) p.fill(RectF(0,0,1000,600), ink);
    std::wstring title;
    switch (page) {
    case Page::Home: break;
    case Page::Editions: title=L"Game editions"; break;
    case Page::Mode:
        title = authored ? L"Custom Levels" : Run::modes[mode];
        if (!authored) p.text(mode == HARD ? L"Hard levels unlock with EMB boss clears." :
            L"Best  " + std::to_wstring(best[mode]), RectF(80,96,840,39), 19, gold);
        break;
    case Page::Seed: {
        title = L"Enter seed";
        GraphicsPath box;
        roundBox(box,seedFrame,9);
        SolidBrush fill{Color(0xff24160d)};
        Pen edge(Color(brass),1.5f);
        graphics.FillPath(&fill,&box);
        graphics.DrawPath(&edge,&box);
        p.text(seedText.empty() ? L"Type a number or use the keypad" : seedText,
            seedFrame, seedText.empty() ? 17.f : 24.f, parchment);
        break;
    }
    case Page::RunFiles: title = L"Run files"; break;
    case Page::Custom: title = L"Master Endless"; break;
    case Page::Loading: title = L"Building board…"; break;
    case Page::Briefing:
        title = run->title();
        if (authored) {
            constexpr float previewStep=22;
            const float x=(1000-previewStep*(board->grid.columns-1))/2;
            BoardArt::paint(p,board->grid,board->grid.initialState(),{},previewStep,x,157,0,0,true);
            p.text(trapBoards[run->stage].note,RectF(170,360,660,76),21,parchment);
        } else {
            const auto description=mode==HARD || mode==MASTER ? L"Alternating wall openings" : wide(board->grid.description());
            p.text(description, RectF(85,135,830,70), 33, gold, true);
            p.text(wide(board->grid.rule()) + (board->field ? L"\n\n"+board->field->hint() : L""),
                RectF(185,213,630,205), 21, parchment);
        }
        break;
    case Page::Play: {
        auto& game = *board;
        p.text(run->title(), RectF(66,23,530,70), 36, ivory, true, StringAlignmentNear);
        const auto now = GetTickCount64();
        const float fraction = std::clamp(1.f - float(double(game.nextTick) - double(now)) / game.interval(now), 0.f, 1.f);
        const float step=std::min({80.f,900.f/(game.grid.columns-1),400.f/(game.grid.rows-1)});
        const float x=(1000-step*(game.grid.columns-1))/2, y=335-step*(game.grid.rows-1)/2;
        auto point=[&](int cell) { return PointF(x+(cell%game.grid.columns)*step,y+(cell/game.grid.columns)*step); };
        BoardArt::paint(p, game.grid, game.position, game.visited, step, x, y, fraction, float(now % 100000) / 1000, authored);
        if (game.field) {
            const auto& field=*game.field;
            auto button=[&](int cell,uint32_t color,bool door) {
                if (cell<0) return;
                const auto at=point(cell);
                p.disc(at.X,at.Y,10,0xff201d1c);
                p.ring(at.X,at.Y,9,2,color);
                if (door) {
                    p.line(at.X-3,at.Y-5,at.X-3,at.Y+5,2,color);
                    p.line(at.X+3,at.Y-5,at.X+3,at.Y+5,2,color);
                } else p.disc(at.X,at.Y,4,color);
            };
            for (const auto& drop : field.drops) if (drop.cell>=0) {
                const auto at=point(drop.cell);
                const uint32_t color=drop.age<0 ? 0xffb48aa9 : 0xffd99adc;
                p.disc(at.X,at.Y+1,12,0xff55395f);
                p.disc(at.X-8,at.Y+6,5,0xff55395f);
                p.disc(at.X+9,at.Y-5,5,0xff55395f);
                p.line(at.X-4,at.Y-2,at.X+2,at.Y-4,2,color);
                p.disc(at.X+6,at.Y-4,2,color);
            }
            for (size_t i=1;i<field.fuse.size() && !field.spent;++i) {
                auto a=point(field.fuse[i-1]), b=point(field.fuse[i]);
                p.line(a.X,a.Y,b.X,b.Y,2,0xffc59d60);
            }
            if (!field.spent && field.lighter>=0) {
                const auto at=point(field.lighter);
                p.fill(RectF(at.X-5,at.Y-4,10,13),0xff8c6735);
                p.line(at.X,at.Y-6,at.X+3,at.Y-12,3,0xfff5c36e);
                p.disc(at.X,at.Y-7,3,0xfffbe4a0);
            }
            if (!field.spent && field.bomb>=0) {
                const auto at=point(field.bomb);
                p.disc(at.X,at.Y,12,0xffa13f28);
                p.ring(at.X,at.Y,12,2,0xfff0895f);
                p.disc(at.X-4,at.Y-4,3,0xffffba8c);
                p.line(at.X+5,at.Y-8,at.X+10,at.Y-13,2,0xffe5a85f);
                p.disc(at.X+10,at.Y-13,2,0xffffe7a4);
            }
            if (field.spark()>=0) {
                const auto at=point(field.spark());
                p.disc(at.X,at.Y,5,0xfffff6d2);
                p.line(at.X-9,at.Y,at.X+9,at.Y,1,0xffefd087);
            }
            if (field.blast>0) {
                const auto at=point(field.bomb);
                p.ring(at.X,at.Y,step,4,0xffffa04c);
            }
            button(field.button,0xff73d2cc,true);
            if (field.door>=0 && !field.doorDestroyed) {
                auto a=point(field.door);
                if (field.doorDirection==0) p.line(a.X+step/2,a.Y-19,a.X+step/2,a.Y+19,5,
                    field.doorOpen ? 0xff435f5b : 0xff73f2ed);
                else p.line(a.X-19,a.Y+step/2,a.X+19,a.Y+step/2,5,
                    field.doorOpen ? 0xff435f5b : 0xff73f2ed);
            }
            button(field.trigger,0xffe29b58,false);
            if (field.gun>=0) {
                constexpr int dx[] = {1,0,-1,0}, dy[] = {0,1,0,-1};
                const auto at=point(field.gun);
                const int vx=dx[field.gunDirection], vy=dy[field.gunDirection];
                p.disc(at.X,at.Y,9,0xff5b4634);
                p.ring(at.X,at.Y,8,2,0xffba8c59);
                p.line(at.X,at.Y,at.X+16*vx,at.Y+16*vy,9,0xff9b7050);
                p.line(at.X+14*vx,at.Y+14*vy,at.X+19*vx,at.Y+19*vy,5,0xffd9ac70);
            }
            for (const auto& shot : field.shots) {
                const auto at=point(shot.cell);
                p.disc(at.X,at.Y,5,0xffffbc63);
            }
        }
        if (game.lifeCell >= 0) {
            const float lx=point(game.lifeCell).X, ly=point(game.lifeCell).Y;
            p.ring(lx,ly,13,2,0xffff8ac1);
            p.line(lx-5,ly,lx+5,ly,2,0xffffcce4);
            p.line(lx,ly-5,lx,ly+5,2,0xffffcce4);
        }
        const int cell = SpinGrid::cell(game.position);
        const float px = point(cell).X, py = point(cell).Y;
        const double angle = (SpinGrid::angle(game.position) + SpinGrid::direction(game.position)*fraction) * 1.57079632679;
        const float fx = px + float(std::cos(angle))*step, fy = py + float(std::sin(angle))*step;
        const unsigned hand = now < game.shieldUntil ? 0xffffd482 : 0xffeafffb;
        if (game.lost) BoardArt::burst(p,px,py,step,std::clamp(float(now-game.lostAt)/450,0.f,1.f));
        else {
        p.line(px, py, fx, fy, 12, 0xff17473e);
        p.line(px, py, fx, fy, 5.33f, hand);
        if (bosses >= 21) p.ring(px,py,step*.23f,1.4f,0xffffd482);
        p.disc(px,py,step*.13f,hand);
        }
        const int bonuses=game.grid.bonusCount(game.visited);
        if (game.bonusCell>=0 && bonuses<=4 && now-game.bonusAt<850) {
            const auto at=point(game.bonusCell);
            const float rise=float(now-game.bonusAt)/28;
            p.text(L"+1000", RectF(at.X-53,at.Y-23-rise,106,24),17,gold,true);
        }
        std::wstring hud = L"Score " + std::to_wstring((authored ? 0 : run->score) + 1000*std::min(4,bonuses));
        if (game.grid.requiredKeys) hud += L"    Keys " +
            std::to_wstring(std::popcount(unsigned(SpinGrid::keys(game.position)))) + L"/" +
            std::to_wstring(std::popcount(unsigned(game.grid.requiredKeys)));
        if (game.item >= 0) hud += L"    •    " + std::wstring(Run::names[game.item]);
        if (run->standalone && mode != HARD) hud += L"    •    Lives " + std::to_wstring(run->lives);
        p.text(hud, RectF(440,36,395,42), 17, accent, false, StringAlignmentFar);
        break;
    }
    case Page::Pause: title = L"Paused"; break;
    case Page::Shop: {
        title = L"Workshop";
        std::wstring row = L"Score  " + std::to_wstring(run->score) + L"    •    Available  " + std::to_wstring(run->wallet);
        if (bosses >= 21) row += L"    •    Master rank";
        p.text(row, RectF(80,100,840,46), 20, gold);
        int i = 0;
        for (const int item : run->offers())
            p.text(Run::descriptions[item], RectF(130,211+i++*88.f,740,26), 17, parchment);
        break;
    }
    case Page::Parts: {
        title = L"Workshop parts";
        p.text(L"Available  " + std::to_wstring(run->wallet) + L"    •    Three slots, two ranks per part",
            RectF(85,100,830,39),19,gold);
        int row=0;
        for (const int id : run->partOffers())
            p.text(Run::partRules[id],RectF(140,204+row++*83.f,720,34),17,parchment);
        break;
    }
    case Page::Result:
        title = cleared ? L"Level cleared" : run->standalone && run->lives && mode != HARD ? L"Life lost" : L"Run ended";
        p.text(L"Score  " + std::to_wstring(run->score), RectF(100,125,800,55), 25, gold);
        break;
    case Page::Controls:
        title = L"Controls";
        p.text(L"Keyboard", RectF(310,101,190,38), 20, gold);
        p.text(L"Controller", RectF(550,101,190,38), 20, gold);
        for (int i = 1; i < 6; ++i) p.text(actions[i], RectF(140,150+(i-1)*57.f,140,42), 20, parchment);
        p.text(L"Esc or Menu pauses    •    F11 toggles fullscreen", RectF(100,530,800,31), 18, gold);
        break;
    case Page::GuestRunning:
        title = L"Emulator session";
        p.text(L"If the game freezes, close the session here.\nThen choose Play to start fresh.", RectF(120,126,760,94), 21, parchment);
        break;
    case Page::Emulation:
        if (!emu.hasVideo()) p.text(L"Starting the original game…", RectF(120,184,760,120), 22, ivory);
        break;
    }
    if (!title.empty()) {
        p.text(title, RectF(65,21,870,63), 39, gold, true, StringAlignmentCenter, L"Georgia");
        p.line(420,90,580,90,1,brass);
        p.disc(500,90,2.5f,gold);
    }
    for (int i = 0; i < int(buttons.size()); ++i) {
        const auto& button = buttons[i];
        const auto& r=button.area;
        GraphicsPath box;
        const bool focused = i==selected;
        roundBox(box,r,menuPage ? 9.f : 16.f);
        if (menuPage) {
            LinearGradientBrush fill(r, Color(focused ? 0xff62401f : 0xff432a17),
                Color(focused ? 0xff352214 : 0xff25160d), LinearGradientModeVertical);
            Pen border(Color(focused ? gold : brass),focused ? 2.f : 1.3f);
            graphics.FillPath(&fill,&box);
            graphics.DrawPath(&border,&box);
            GraphicsPath trim;
            auto inset = r;
            inset.Inflate(-3,-3);
            roundBox(trim,inset,6);
            Pen inner(Color(focused ? 0xffad8549 : 0xff69502e),1.f);
            graphics.DrawPath(&inner,&trim);
            p.text(button.title,r,18,parchment,true,StringAlignmentCenter,L"Georgia");
        } else {
            SolidBrush fill(Color(focused ? 0xff3d786e : 0xff224248));
            Pen border(Color(0x6399c6b9),1);
            graphics.FillPath(&fill,&box);
            graphics.DrawPath(&border,&box);
            p.text(button.title,r,19,ivory);
        }
    }
    if (!status.empty() && page != Page::Play) p.text(status, RectF(170,568,660,30), 16, 0xffffca88);
    Graphics output(dc);
    output.DrawImage(&frame, 0, 0, width, height);
}

LRESULT CALLBACK wndProc(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        app->window = hwnd;
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,LONG_PTR(app));
    }
    if (!app) return DefWindowProcW(hwnd,message,w,l);
    try {
        switch (message) {
        case WM_CREATE: app->build(); SetTimer(hwnd,1,15,nullptr); return 0;
        case WM_TIMER: app->tick(); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT state{};
            auto dc = BeginPaint(hwnd,&state);
            RECT size{};
            GetClientRect(hwnd,&size);
            app->render(dc,size.right,size.bottom);
            EndPaint(hwnd,&state);
            return 0;
        }
        case WM_PRINTCLIENT: {
            RECT size{};
            GetClientRect(hwnd,&size);
            app->render(reinterpret_cast<HDC>(w),size.right,size.bottom);
            return 0;
        }
        case WM_SIZE:
            InvalidateRect(hwnd,nullptr,FALSE);
            return 0;
        case WM_ENTERSIZEMOVE:
            if (app->page==Page::Emulation) app->movingGuest=true;
            return 0;
        case WM_EXITSIZEMOVE:
            if (app->movingGuest) {
                app->movingGuest=false;
                app->emu.resumeTiming();
                InvalidateRect(hwnd,nullptr,FALSE);
            }
            return 0;
        case WM_CHAR:
            if (app->page == Page::Seed) {
                if (w == VK_BACK || w == L'-' || w == L'+' || (w >= L'0' && w <= L'9'))
                    app->selected = 0;
                app->seedCharacter(wchar_t(w));
                return 0;
            }
            break;
        case WM_GETMINMAXINFO: reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize = {700,450}; return 0;
        case WM_KEYDOWN: case WM_KEYUP:
            app->key(int(w),message==WM_KEYDOWN,message==WM_KEYDOWN && (l&(1LL<<30))); return 0;
        case WM_LBUTTONDOWN: case WM_LBUTTONUP:
            app->mouse(GET_X_LPARAM(l),GET_Y_LPARAM(l),message==WM_LBUTTONDOWN);
            if (message==WM_LBUTTONUP && GetCapture()==hwnd) ReleaseCapture();
            return 0;
        case WM_MOUSEMOVE:
            if (app->page==Page::Emulation) app->emu.pointer(GET_X_LPARAM(l),GET_Y_LPARAM(l));
            return 0;
        case WM_KILLFOCUS: app->clearInput(); app->pause(); return 0;
        case WM_CLOSE:
            if (!app->stopGuest()) return 0;
            if (app->page==Page::Emulation) app->emu.close(true);
            DestroyWindow(hwnd); return 0;
        case WM_DESTROY: KillTimer(hwnd,1); PostQuitMessage(0); return 0;
        }
    } catch (const std::exception& error) {
        app->status = wide(error.what());
        InvalidateRect(hwnd,nullptr,FALSE);
        if (message==WM_TIMER && app->page==Page::Emulation) {
            MessageBoxW(hwnd, app->status.c_str(), L"Emulator error", MB_OK | MB_ICONERROR);
            DestroyWindow(hwnd);
        }
    }
    return DefWindowProcW(hwnd,message,w,l);
}

int messageLoop(HWND hwnd,bool guest) {
    // A WM_TIMER alone is too coarse for the guest's video and audio cadence.
    HANDLE timer=guest ? CreateWaitableTimerExW(nullptr,nullptr,0x00000002,
        TIMER_MODIFY_STATE | SYNCHRONIZE) : nullptr;
    if (timer) {
        LARGE_INTEGER due{};
        due.QuadPart=-10000;
        if (SetWaitableTimer(timer,&due,4,nullptr,nullptr,FALSE)) KillTimer(hwnd,1);
        else {
            CloseHandle(timer);
            timer=nullptr;
        }
    }
    MSG event{};
    int result=0;
    if (timer) {
        for (;;) {
            while (PeekMessageW(&event,nullptr,0,0,PM_REMOVE)) {
                if (event.message==WM_QUIT) {
                    CloseHandle(timer);
                    return int(event.wParam);
                }
                TranslateMessage(&event);
                DispatchMessageW(&event);
            }
            const auto ready=MsgWaitForMultipleObjectsEx(1,&timer,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            if (ready==WAIT_FAILED) {
                SetTimer(hwnd,1,15,nullptr);
                break;
            }
            if (ready==WAIT_OBJECT_0 && !PeekMessageW(&event,nullptr,0,0,PM_NOREMOVE))
                SendMessageW(hwnd,WM_TIMER,1,0);
        }
        CloseHandle(timer);
    }
    while ((result=GetMessageW(&event,nullptr,0,0))>0) {
        TranslateMessage(&event);
        DispatchMessageW(&event);
    }
    return result<0 ? 1 : int(event.wParam);
}
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR args,int) {
    SetProcessDPIAware();
    ULONG_PTR token = 0;
    GdiplusStartupInput startup;
    if (GdiplusStartup(&token,&startup,nullptr)!=Ok) return 1;
    int result = 0;
    try {
        App app;
        std::wstring_view arguments(args);
        for (int edition=0; edition<2; ++edition) {
            std::wstring prefix = edition ? L"--guest clockwerx" : L"--guest ultimate";
            if (arguments != prefix + L" play" && arguments != prefix + L" continue") continue;
            app.guestEdition = edition;
            app.resumeGuest = arguments.ends_with(L" continue");
            app.guestLaunching = true;
        }
        auto icon = [instance](int widthMetric, int heightMetric) {
            return static_cast<HICON>(LoadImageW(instance,MAKEINTRESOURCEW(appIconResource),IMAGE_ICON,
                GetSystemMetrics(widthMetric),GetSystemMetrics(heightMetric),LR_SHARED));
        };
        WNDCLASSEXW klass{sizeof(WNDCLASSEXW)};
        klass.lpfnWndProc = wndProc;
        klass.hInstance = instance;
        klass.hCursor = LoadCursorW(nullptr,IDC_ARROW);
        klass.lpszClassName = L"SpinDoctorDesktop";
        klass.hIcon = icon(SM_CXICON,SM_CYICON);
        klass.hIconSm = icon(SM_CXSMICON,SM_CYSMICON);
        RegisterClassExW(&klass);
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA,0,&work,0);
        const int width=std::clamp(int(work.right-work.left)-48,700,1440);
        const int height=std::clamp(int(work.bottom-work.top)-48,450,900);
        auto hwnd = CreateWindowExW(0,klass.lpszClassName,L"Spin Doctor",WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
            CW_USEDEFAULT,CW_USEDEFAULT,width,height,nullptr,nullptr,instance,&app);
        if (!hwnd) throw std::runtime_error("Could not create window");
        const bool guest=app.guestLaunching;
        if (guest) app.open(Page::Emulation);
        ShowWindow(hwnd,SW_SHOWNORMAL);
        result=messageLoop(hwnd,guest);
    } catch (const std::exception& error) {
        MessageBoxW(nullptr,wide(error.what()).c_str(),L"Spin Doctor",MB_OK|MB_ICONERROR);
        result = 1;
    }
    GdiplusShutdown(token);
    return result;
}

