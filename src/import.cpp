// SPDX-License-Identifier: GPL-2.0-or-later
// Repackages the files accepted by the Android GameArchive and EditionArchive importers.
#define NOMINMAX
#include <windows.h>
#include <zlib.h>
#include "emulator.hpp"
#include "ultimate_disc.hpp"
#include <algorithm>
#include <array>
#include <fstream>
#include <map>
#include <regex>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
namespace {
using Bytes = std::vector<unsigned char>;
using Files = std::map<std::string, Bytes>;
constexpr size_t MiB = 1024*1024;
constexpr const char* calibration = "SVGA256.DRV640x480x8(0,12)v4.0.0.58-5D70-1.0.0.37="
    "ECHGECHGECHGECHGDDFFDDFFDDHFDDHGZZZZZZZZZZZZZZZZDDFFFDFFDDFFDDFF1F";

uint32_t little(const Bytes& data, size_t offset, size_t count = 4) {
    if (offset > data.size() || count > data.size()-offset) throw std::runtime_error("Truncated archive");
    uint32_t result = 0;
    for (size_t i = 0; i < count; ++i) result |= uint32_t(data[offset+i]) << (8*i);
    return result;
}
std::string upper(std::string name) {
    for (char& c : name) {
        if (c >= 'a' && c <= 'z') c = char(c-'a'+'A');
        if (c == '\\') c = '/';
    }
    return name;
}
std::string leaf(const std::string& name) { return name.substr(name.rfind('/')+1); }
bool wing(const std::string& name) {
    return name=="WING.DLL" || name=="WINGDE.DLL" || name=="WINGDIB.DRV" || name=="WINGPAL.WND";
}
bool ini(const std::string& name) {
    return name=="CONTROL.INI" || name=="MOUSE.INI" || name=="SYSTEM.INI" || name=="WAVEMIX.INI" || name=="WIN.INI";
}
void insert(Files& files, std::string name, Bytes data) {
    if (!files.try_emplace(std::move(name),std::move(data)).second)
        throw std::runtime_error("Archive contains a duplicate required filename");
}
class ZipReader {
    Bytes bytes;
    size_t center;
    unsigned entries;
public:
    explicit ZipReader(const fs::path& path) {
        const auto size = fs::file_size(path);
        if (size < 22 || size > 920*MiB) throw std::runtime_error("ZIP archive size is outside supported limits");
        bytes.resize(size_t(size));
        std::ifstream in(path,std::ios::binary);
        in.read(reinterpret_cast<char*>(bytes.data()),bytes.size());
        if (!in) throw std::runtime_error("Could not read ZIP");
        size_t end = bytes.size()-22;
        while (little(bytes,end)!=0x06054b50 || end+22+little(bytes,end+20,2)!=bytes.size()) {
            if (end==0 || bytes.size()-end>65557) throw std::runtime_error("ZIP directory not found");
            --end;
        }
        const auto length = little(bytes,end+12);
        center = little(bytes,end+16);
        entries = little(bytes,end+10,2);
        if (little(bytes,end+4) != 0 || center > end || length > end-center || entries >= 0xffff)
            throw std::runtime_error("Unsupported ZIP directory");
    }
    template <typename Handler> void each(Handler handler) const {
        size_t at = center;
        for (unsigned i=0;i<entries;++i) {
            if (little(bytes,at)!=0x02014b50) throw std::runtime_error("Malformed ZIP entry");
            const auto flags = little(bytes,at+8,2);
            const auto method = little(bytes,at+10,2);
            const auto crc = little(bytes,at+16);
            const auto stored = little(bytes,at+20);
            const auto size = little(bytes,at+24);
            const auto length = little(bytes,at+28,2);
            const auto extras = little(bytes,at+30,2);
            const auto comment = little(bytes,at+32,2);
            const auto local = size_t(little(bytes,at+42));
            if (at+46+length+extras+comment>bytes.size()) throw std::runtime_error("Truncated ZIP entry");
            const auto name = upper(std::string(reinterpret_cast<const char*>(bytes.data()+at+46),length));
            at += 46+length+extras+comment;
            if (name.empty() || name.back()=='/') continue;
            handler(name,[&](size_t maximum) {
                if ((flags&1) || size>maximum || little(bytes,local)!=0x04034b50)
                    throw std::runtime_error("Unsupported ZIP entry or import size limit exceeded");
                const size_t offset=local+30+little(bytes,local+26,2)+little(bytes,local+28,2);
                if (offset>bytes.size() || stored>bytes.size()-offset) throw std::runtime_error("Truncated ZIP content");
                Bytes payload;
                if (method==0 && stored==size) payload.assign(bytes.begin()+offset,bytes.begin()+offset+stored);
                else if (method==8) {
                    payload.resize(std::max(1u,size));
                    z_stream stream{};
                    stream.next_in = const_cast<Bytef*>(bytes.data()+offset);
                    stream.avail_in = stored;
                    stream.next_out = payload.data();
                    stream.avail_out = uInt(payload.size());
                    if (inflateInit2(&stream,-MAX_WBITS)!=Z_OK) throw std::runtime_error("Could not initialize ZIP decompression");
                    const auto result=inflate(&stream,Z_FINISH);
                    inflateEnd(&stream);
                    if (result!=Z_STREAM_END || stream.total_out!=size) throw std::runtime_error("ZIP decompression failed");
                    payload.resize(size);
                } else throw std::runtime_error("Unsupported ZIP compression");
                if (crc32(0,payload.data(),uInt(payload.size()))!=crc) throw std::runtime_error("ZIP checksum mismatch");
                return payload;
            });
        }
    }
};
void put(std::ostream& out,uint32_t value,int bytes) {
    for (int i=0;i<bytes;++i) out.put(char(value>>(8*i)));
}
void writeZip(const fs::path& path,const Files& files) {
    auto temporary = path;
    temporary += L".importing";
    std::ofstream out(temporary,std::ios::binary|std::ios::trunc);
    struct Entry { uint32_t offset, checksum, length; std::string name; };
    std::vector<Entry> central;
    for (const auto& [name,data] : files) {
        Entry entry{uint32_t(out.tellp()),uint32_t(crc32(0,data.data(),uInt(data.size()))),uint32_t(data.size()),name};
        central.push_back(entry);
        put(out,0x04034b50,4);
        put(out,20,2); put(out,0,2); put(out,0,2); put(out,0x00210000,4);
        put(out,entry.checksum,4); put(out,entry.length,4); put(out,entry.length,4);
        put(out,uint32_t(name.size()),2); put(out,0,2);
        out.write(name.data(),name.size());
        out.write(reinterpret_cast<const char*>(data.data()),data.size());
    }
    const auto start=uint32_t(out.tellp());
    for (const auto& entry : central) {
        put(out,0x02014b50,4);
        put(out,20,2); put(out,20,2); put(out,0,2); put(out,0,2); put(out,0x00210000,4);
        put(out,entry.checksum,4); put(out,entry.length,4); put(out,entry.length,4);
        put(out,uint32_t(entry.name.size()),2); put(out,0,2); put(out,0,2);
        put(out,0,2); put(out,0,2); put(out,0,4); put(out,entry.offset,4);
        out.write(entry.name.data(),entry.name.size());
    }
    const auto length=uint32_t(out.tellp())-start;
    put(out,0x06054b50,4); put(out,0,4);
    put(out,uint32_t(central.size()),2); put(out,uint32_t(central.size()),2);
    put(out,length,4); put(out,start,4); put(out,0,2);
    out.close();
    if (!out || !MoveFileExW(temporary.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) {
        std::error_code ignored;
        fs::remove(temporary,ignored);
        throw std::runtime_error("Could not commit imported files");
    }
}
void replace(std::string& text,std::string_view from,std::string_view to) {
    size_t pos=0;
    while ((pos=text.find(from,pos))!=text.npos) {
        text.replace(pos,from.size(),to);
        pos += to.size();
    }
}
Bytes prepareIni(Bytes input,const std::string& name,bool clock) {
    std::string text(input.begin(),input.end());
    replace(text,"D:\\WINDOWS","C:\\WINDOWS");
    replace(text,"d:\\windows","c:\\windows");
    if (name=="WIN.INI") {
        std::string line=calibration;
        if (clock) replace(line,"-5D70-","-5D72-");
        const auto key=line.substr(0,line.find('=')+1);
        std::string rebuilt;
        for (size_t i=0;i<text.size();) {
            size_t end=text.find('\n',i);
            if (end==text.npos) end=text.size(); else ++end;
            if (!std::string_view(text).substr(i,end-i).starts_with(key)) rebuilt.append(text,i,end-i);
            i=end;
        }
        text=std::move(rebuilt);
        if (text.find("[WinG]\r\n")!=text.npos) replace(text,"[WinG]\r\n","[WinG]\r\n"+line+"\r\n");
        else text += "\r\n[WinG]\r\n"+line+"\r\n";
    }
    return Bytes(text.begin(),text.end());
}
bool acceptedClock(const std::string& name) {
    static const std::regex pattern("(?:[0-9]{3,5}\\.BM[P_]|CLOCKWRX\\.(?:EXE|EX_|INI|IN_)|"
        "CWX[A-Z]+\\.(?:BIN|BI_|DLL|DL_)|LEVELS\\.(?:CLL|CL_)|MAC2WIN\\.(?:DLL|DL_)|"
        "SONG[A-Z]\\.(?:MID|MI_)|WING(?:DE|DIB|PAL)?\\.(?:DLL|DL_|DRV|DR_|WND|WN_))");
    return std::regex_match(name,pattern);
}
Bytes expand(Bytes input) {
    if (input.size()<14 || input[8]!='A') throw std::runtime_error("Unsupported SZDD file");
    const auto size=little(input,10);
    if (size>16*MiB) throw std::runtime_error("Expanded game file too large");
    Bytes output;
    output.reserve(size);
    std::array<unsigned char,4096> ring;
    ring.fill(32);
    size_t cursor=4080, at=14;
    auto read = [&] {
        if (at>=input.size()) throw std::runtime_error("Truncated SZDD file");
        return input[at++];
    };
    auto emit = [&](unsigned char value) {
        output.push_back(value);
        ring[cursor]=value;
        cursor=(cursor+1)&4095;
    };
    while (output.size()<size) {
        const auto flags=read();
        for (int bit=0;bit<8 && output.size()<size;++bit) {
            if (flags&(1<<bit)) emit(read());
            else {
                const unsigned low=read(), high=read();
                const unsigned offset=low|((high&240)<<4), count=(high&15)+3;
                if (count>size-output.size()) throw std::runtime_error("Invalid SZDD match");
                for (unsigned i=0;i<count;++i) emit(ring[(offset+i)&4095]);
            }
        }
    }
    return output;
}
void addClock(Files& files,std::string name,Bytes data) {
    if (data.size()>=14 && std::equal(data.begin(),data.begin()+4,"SZDD")) {
        char last=upper(std::string(1,char(data[9])))[0];
        if (!last) {
            const std::map<std::string,char> endings{{"BM_",'P'},{"EX_",'E'},{"IN_",'I'},{"BI_",'N'},
                {"DL_",'L'},{"CL_",'L'},{"MI_",'D'},{"DR_",'V'},{"WN_",'D'}};
            const auto it=endings.find(name.substr(name.rfind('.')+1));
            if (it!=endings.end()) last=it->second;
        }
        if (last<'A'||last>'Z') throw std::runtime_error("Invalid SZDD filename");
        name.back()=last;
        data=expand(std::move(data));
    }
    insert(files,name,std::move(data));
}
void readDisc(Files& files, const Bytes& disc) {
    auto extent=[&](uint32_t sector,size_t length) {
        if (length>16*MiB) throw std::runtime_error("ClockWerx CD extent too large");
        Bytes data;
        data.reserve(length);
        while (length) {
            const size_t offset=size_t(sector++)*2352+16;
            const size_t amount=std::min(length,size_t(2048));
            if (offset>disc.size() || amount>disc.size()-offset) throw std::runtime_error("Truncated ClockWerx CD");
            data.insert(data.end(),disc.begin()+offset,disc.begin()+offset+amount);
            length-=amount;
        }
        return data;
    };
    const auto descriptor=extent(16,2048);
    if (!std::equal(descriptor.begin()+1,descriptor.begin()+6,"CD001")) throw std::runtime_error("Expected ClockWerx MODE1/2352 CD");
    const auto root=extent(little(descriptor,158),little(descriptor,166));
    size_t total=0;
    for (size_t at=0;at<root.size();) {
        const unsigned length=root[at];
        if (!length) { at=(at/2048+1)*2048; continue; }
        if (length<34 || length>root.size()-at || 33u+root[at+32]>length)
            throw std::runtime_error("Malformed ClockWerx disc directory");
        std::string name(reinterpret_cast<const char*>(root.data()+at+33),root[at+32]);
        name=upper(name.substr(0,name.find(';')));
        if (!(root[at+25]&2) && acceptedClock(name)) {
            const auto size=little(root,at+10);
            if (size>48*MiB-total) throw std::runtime_error("ClockWerx payload exceeds size limit");
            total+=size;
            addClock(files,name,extent(little(root,at+2),size));
        }
        at+=length;
    }
}
}
void buildGameZip(const fs::path& game,const fs::path& runtime,const fs::path& directory,bool clockwerx) {
    Files content, original;
    size_t runtimeBytes=0, gameBytes=0;
    static const std::regex winPath("WINDOWS/(SYSTEM/)?[A-Z0-9_.!$~+-]+");
    static const std::regex gameName("[A-Z0-9_]{1,8}\\.[A-Z0-9]{1,3}");
    const bool reuseRuntime=runtime.empty() && !clockwerx;
    ZipReader(reuseRuntime ? directory/L"game.zip" : runtime).each([&](const std::string& path,auto read) {
        const auto name=leaf(path);
        if (wing(name)) return;
        const bool backup=!reuseRuntime && path.starts_with("INIBACK/") && ini(name);
        if (!backup && !std::regex_match(path,winPath)) return;
        if (!reuseRuntime && !backup && path=="WINDOWS/"+name && ini(name)) return;
        auto data=read(24*MiB-runtimeBytes);
        runtimeBytes+=data.size();
        if (backup) insert(content,"WINDOWS/"+name,prepareIni(std::move(data),name,clockwerx));
        else insert(content,path,std::move(data));
    });
    for (const auto* required : {"WINDOWS/WIN.COM","WINDOWS/PROGMAN.EXE","WINDOWS/SYSTEM.INI",
         "WINDOWS/WIN.INI","WINDOWS/SYSTEM/SVGA256.DRV"})
        if (!content.contains(required)) throw std::runtime_error(std::string("Runtime ZIP missing ")+required);
    if (!clockwerx && (upper(game.extension().string())==".ISO" || hasIso9660Volume(game))) {
        original=readUltimateDisc(game);
    } else {
        bool foundDisc=false;
        ZipReader(game).each([&](const std::string& path,auto read) {
            const auto name=leaf(path);
            if (clockwerx && name.ends_with(".BIN") && !name.starts_with("CWX")) {
                if (foundDisc) throw std::runtime_error("Multiple ClockWerx disc images");
                foundDisc=true;
                readDisc(original,read(900*MiB));
            } else if (clockwerx ? acceptedClock(name) : std::regex_match(name,gameName)) {
                auto bytes=read(std::min<size_t>(16*MiB,48*MiB-gameBytes));
                gameBytes+=bytes.size();
                if (clockwerx) addClock(original,name,std::move(bytes));
                else insert(original,name,std::move(bytes));
            }
        });
    }
    const std::string executable=clockwerx ? "CLOCKWRX.EXE" : "USD.EXE";
    for (const auto& required : {executable,std::string("CWXGRAFX.BIN"),std::string("CWXTITLE.BIN"),std::string("LEVELS.CLL")})
        if (!original.contains(required)) throw std::runtime_error("Game files are missing "+required);
    for (auto& [name,data] : original)
        insert(content,(wing(name)?"WINDOWS/SYSTEM/":"SPINDOC/")+name,std::move(data));
    const std::string launch="@ECHO OFF\r\nPATH C:\\WINDOWS;C:\\WINDOWS\\SYSTEM\r\nCD \\SPINDOC\r\n"
        "C:\\WINDOWS\\WIN.COM C:\\SPINDOC\\"+executable+"\r\n";
    insert(content,"DOSBOX.BAT",Bytes(launch.begin(),launch.end()));
    fs::create_directories(directory);
    writeZip(directory/L"game.zip",content);
}
