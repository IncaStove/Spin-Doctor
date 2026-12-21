// SPDX-License-Identifier: GPL-2.0-or-later
// Renders game screens through the same desktop drawing code as WM_PAINT.
#include "../src/desktop.cpp"
#include <iostream>
#include <span>

namespace {
CLSID pngEncoder() {
    UINT count=0,bytes=0;
    GetImageEncodersSize(&count,&bytes);
    std::vector<std::byte> buffer(bytes);
    auto* codecs=reinterpret_cast<ImageCodecInfo*>(buffer.data());
    GetImageEncoders(count,bytes,codecs);
    for (UINT i=0;i<count;++i) if (std::wcscmp(codecs[i].MimeType,L"image/png")==0) return codecs[i].Clsid;
    throw std::runtime_error("Could not find the PNG encoder");
}
void capture(App& app,const fs::path& file,const CLSID& encoder,int width=1200,int height=720) {
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=width;
    info.bmiHeader.biHeight=-height;
    info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;
    HDC dc=CreateCompatibleDC(nullptr);
    void* pixels=nullptr;
    HBITMAP image=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    if (!image) {
        DeleteDC(dc);
        throw std::runtime_error("Could not allocate capture bitmap");
    }
    const auto previous=SelectObject(dc,image);
    app.render(dc,width,height);
    Status result;
    {
        Bitmap bitmap(width,height,width*4,PixelFormat32bppRGB,static_cast<BYTE*>(pixels));
        result=bitmap.Save(file.c_str(),&encoder,nullptr);
    }
    SelectObject(dc,previous);
    DeleteObject(image);
    DeleteDC(dc);
    if (result!=Ok) throw std::runtime_error("Could not save screenshot");
}
}
int wmain(int argc,wchar_t** argv) {
    if (argc==4 && std::wcscmp(argv[1],L"--guest")==0) {
        // Stand in for a guest process that has stopped responding.
        Sleep(15000);
        return 3;
    }
    if (argc!=2) return 2;
    GdiplusStartupInput startup;
    ULONG_PTR token=0;
    if (GdiplusStartup(&token,&startup,nullptr)!=Ok) return 2;
    int result=0;
    try {
        auto directory=fs::path(argv[1]);
        if (directory!=L"--check-recovery") fs::create_directories(directory);
        const auto encoder=pngEncoder();
        App app;
        app.window=CreateWindowExW(0,L"STATIC",L"Capture",WS_POPUP,0,0,1000,600,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        if (!app.window) throw std::runtime_error("Could not create capture window");
        if (std::wcscmp(argv[1],L"--check-recovery")==0) {
            app.startGuest(0, false);
            if (app.page != Page::GuestRunning || app.buttons.size() != 2
                || WaitForSingleObject(app.guestProcess, 0) != WAIT_TIMEOUT)
                throw std::runtime_error("Guest recovery controls unavailable");
            HANDLE child = nullptr;
            if (!DuplicateHandle(GetCurrentProcess(), app.guestProcess, GetCurrentProcess(),
                                 &child, SYNCHRONIZE, FALSE, 0))
                throw std::runtime_error("Couldn't monitor recovery fixture");
            app.releaseGuestHandles();
            const DWORD closed = WaitForSingleObject(child, 5000);
            CloseHandle(child);
            if (closed != WAIT_OBJECT_0) throw std::runtime_error("Guest survived launcher shutdown");
            std::cout << "Launcher stays available and closes a stuck guest on shutdown\n";
        } else {
            app.open(Page::Home);
            capture(app,directory/"Home.png",encoder,1440,864);
            if(app.buttons.size()!=8 || !app.buttons[0].click || !app.buttons[6].click) throw std::runtime_error("Home entries");
            app.buttons[1].click=[]{}; // Preview a saved game without touching local saves.
            capture(app,directory/"Resume.png",encoder,1536,684);
            app.command(6);
            if(app.page!=Page::Editions)throw std::runtime_error("Game editions");
            capture(app,directory/"Editions.png",encoder);
            app.open(Page::Home);
            app.command(4);
            if(app.mode!=HARD || app.page!=Page::Mode)throw std::runtime_error("Hard levels");
            app.command(int(app.buttons.size())-3);
            if(!app.authored || app.buttons.size()!=std::size(trapBoards)+2)throw std::runtime_error("Custom levels");
            capture(app,directory/"Custom Levels.png",encoder);
            for (const int stage : {8,9}) {
                app.command(stage);
                if (app.page!=Page::Loading || app.work.wait_for(std::chrono::seconds(5))!=std::future_status::ready)
                    throw std::runtime_error("New custom level did not load");
                app.tick();
                if (app.page!=Page::Briefing || !app.run || app.run->stage!=stage)
                    throw std::runtime_error("New custom level did not open");
                app.open(Page::Mode);
            }
            app.authored=false;
            app.buttons.clear();
            app.page=Page::Play;
            std::mt19937 random(4528781);
            for (const int stage : {0,5,11}) {
                const uint32_t seed=random();
                app.mode=ENDLESS;
                app.run=Run{ENDLESS,int64_t(seed),stage};

                app.board.emplace(*app.run);
                app.board->nextTick=GetTickCount64()+app.board->interval(GetTickCount64())/2;
                app.build();
                capture(app,directory/(L"endless-"+std::to_wstring(stage+1)+L"-seed-"+std::to_wstring(seed)+L".png"),encoder);
            }
            std::array<int,std::size(trapBoards)> order{};
            for (int i=0;i<int(order.size());++i) order[i]=i;
            std::shuffle(order.begin(),order.end(),random);
            app.mode=HARD;
            app.authored=true;
            for (const int stage : order) {
                app.run=Run{HARD,0,stage};
                app.run->authored=true;
                app.board.emplace(*app.run);
                app.board->nextTick=GetTickCount64()+app.board->interval(GetTickCount64())/2;
                app.build();
                capture(app,directory/(std::wstring(trapBoards[stage].name)+L".png"),encoder);
            }
        }
        DestroyWindow(app.window);
    } catch (const std::exception& error) {
        std::cerr<<error.what()<<'\n';
        result=1;
    }
    GdiplusShutdown(token);
    return result;
}
