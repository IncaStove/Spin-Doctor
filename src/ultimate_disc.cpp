// SPDX-License-Identifier: GPL-2.0-or-later
#include "ultimate_disc.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <mutex>
#include <regex>
#include <span>
#include <stdexcept>
#include <string_view>

extern "C" {
#include "third_party/blast.h"
}
#undef local

namespace {
using Bytes = std::vector<unsigned char>;
using View = std::span<const unsigned char>;
constexpr uint32_t sectorSize = 2048;
constexpr size_t MiB = 1024 * 1024;
constexpr uint32_t formatSignature = 0x8c655d13;

uint32_t little(View data, size_t position, size_t count = 4) {
    if (position > data.size() || count > data.size() - position)
        throw std::runtime_error("Truncated Ultimate installer archive.");
    uint32_t value = 0;
    for (size_t i=0;i<count;++i) value |= uint32_t(data[position+i]) << (8*i);
    return value;
}

bool isoDescriptor(View descriptor) {
    return descriptor.size() >= 7 && descriptor[6] == 1 &&
        std::equal(descriptor.begin()+1,descriptor.begin()+6,"CD001");
}

class Disc {
    std::ifstream in;
    uint64_t length;

public:
    explicit Disc(const std::filesystem::path& path)
        : in(path,std::ios::binary), length(std::filesystem::file_size(path)) {
        if (!in || length > 128*MiB) throw std::runtime_error("Could not open the Ultimate ISO or it exceeds 128 MiB.");
    }

    Bytes read(uint64_t sector, uint32_t count) {
        const auto offset = sector*sectorSize;
        if (offset > length || count > length-offset || count > 16*MiB)
            throw std::runtime_error("Invalid extent in the Ultimate ISO.");
        Bytes bytes(count);
        in.seekg(static_cast<std::streamoff>(offset));
        if (count && !in.read(reinterpret_cast<char*>(bytes.data()),count))
            throw std::runtime_error("Could not read the Ultimate ISO.");
        return bytes;
    }

    Bytes root() {
        for (uint32_t sector=16;sector<64;++sector) {
            const auto descriptor = read(sector,sectorSize);
            if (!isoDescriptor(descriptor) || descriptor[0]==255) break;
            if (descriptor[0]!=1) continue;
            if (little(descriptor,128,2)!=sectorSize || descriptor[156]<34)
                throw std::runtime_error("Unsupported ISO 9660 directory.");
            return read(little(descriptor,158),little(descriptor,166));
        }
        throw std::runtime_error("The disc does not contain a Windows ISO 9660 volume.");
    }
};

std::string filename(View field) {
    std::string value(field.begin(),field.end());
    std::transform(value.begin(),value.end(),value.begin(),[](unsigned char c) {
        return char(c>='a' && c<='z' ? c-'a'+'A' : c);
    });
    return value;
}

Bytes unpack(View packed, size_t size, bool stored) {
    if (stored) {
        if (packed.size()!=size) throw std::runtime_error("Incorrect size for a stored installer file.");
        return {packed.begin(),packed.end()};
    }
    struct Output {
        Bytes bytes;
        size_t limit;
    } output{{},size};
    output.bytes.reserve(size);
    auto collect = [](void* user, unsigned char* buffer, unsigned count) -> int {
        auto& result = *static_cast<Output*>(user);
        if (count > result.limit-result.bytes.size()) return 1;
        result.bytes.insert(result.bytes.end(),buffer,buffer+count);
        return 0;
    };
    auto exhausted = [](void*, unsigned char**) -> unsigned { return 0; };
    auto available = static_cast<unsigned>(packed.size());
    auto* data = const_cast<unsigned char*>(packed.data()); // blast does not write its input.
    int result;
    {
        // The upstream decoder initializes a shared table on its first call.
        static std::mutex lock;
        const std::lock_guard guard(lock);
        result = blast(exhausted,nullptr,collect,&output,&available,&data);
    }
    if (result || output.bytes.size()!=size) throw std::runtime_error("Could not decompress an Ultimate installer file.");
    return std::move(output.bytes);
}

// InstallShield 3 directory layout reference: wfr/unshieldv3, ISArchiveV3.h.
void extractArchive(View archive, UltimateFiles& result, size_t& total) {
    if (archive.size()<59 || little(archive,0)!=formatSignature || little(archive,4)!=0x02013a ||
        little(archive,10,2)!=0) throw std::runtime_error("Expected a single-volume InstallShield 3 archive.");
    const auto toc = little(archive,41);
    const auto directories = little(archive,49,2);
    const auto count = little(archive,12,2);
    if (toc<59 || toc>=archive.size() || count>512 || directories>count)
        throw std::runtime_error("Invalid Ultimate installer table.");
    size_t at = toc;
    unsigned fileCount = 0;
    for (uint32_t dir=0;dir<directories;++dir) {
        fileCount += little(archive,at,2);
        const auto record = little(archive,at+2,2);
        if (record<6 || record>archive.size()-at || little(archive,at+4,2)>record-6)
            throw std::runtime_error("Invalid Ultimate installer directory.");
        at += record;
    }
    if (fileCount!=count) throw std::runtime_error("Incorrect number of files in the Ultimate installer.");
    static const std::regex validName("[A-Z0-9_]{1,8}\\.[A-Z0-9]{1,3}");
    for (unsigned i=0;i<count;++i) {
        const auto length = little(archive,at+23,2);
        if (length<30 || length>archive.size()-at || 30u+archive[at+29]>length)
            throw std::runtime_error("Invalid Ultimate installer file record.");
        const auto name = filename(archive.subspan(at+30,archive[at+29]));
        const auto size = little(archive,at+3);
        const auto packed = little(archive,at+7);
        const auto offset = little(archive,at+11);
        const auto flags = archive[at+25];
        if (archive[at+26] || offset<59 || offset>toc || packed>toc-offset || size>8*MiB ||
            size>48*MiB-total || !std::regex_match(name,validName))
            throw std::runtime_error("Unsupported file in the Ultimate installer.");
        if (!result.try_emplace(name,unpack(archive.subspan(offset,packed),size,(flags&0x10)!=0)).second)
            throw std::runtime_error("Duplicate file in the Ultimate installer.");
        total += size;
        at += length;
    }
}
}

bool hasIso9660Volume(const std::filesystem::path& path) {
    std::ifstream input(path,std::ios::binary);
    std::array<unsigned char,7> descriptor{};
    input.seekg(16*sectorSize);
    return bool(input.read(reinterpret_cast<char*>(descriptor.data()),descriptor.size())) && isoDescriptor(descriptor);
}

UltimateFiles readUltimateDisc(const std::filesystem::path& path) {
    Disc disc(path);
    const auto root = disc.root();
    UltimateFiles files;
    size_t total = 0;
    bool game = false, wing = false;
    for (size_t at=0;at<root.size();) {
        const auto length = root[at];
        if (!length) {
            at = (at/sectorSize+1)*sectorSize;
            continue;
        }
        if (length<34 || length>root.size()-at || length>sectorSize-at%sectorSize || 33u+root[at+32]>length)
            throw std::runtime_error("Malformed Ultimate ISO directory.");
        auto name = filename(View(root).subspan(at+33,root[at+32]));
        if (const auto version=name.find(';');version!=name.npos) name.resize(version);
        if (!(root[at+25]&2) && (name=="XUSD.Z" || name=="WING.Z")) {
            auto& found = name=="XUSD.Z" ? game : wing;
            if (found || (root[at+25]&0x80)) throw std::runtime_error("The ISO has multiple installer extents.");
            auto archive = disc.read(uint64_t(little(root,at+2))+root[at+1],little(root,at+10));
            extractArchive(archive,files,total);
            found = true;
        }
        at += length;
    }
    for (const auto* required : {"USD.EXE","CWXGRAFX.BIN","CWXTITLE.BIN","LEVELS.CLL",
                                 "WING.DLL","WINGDE.DLL","WINGDIB.DRV","WINGPAL.WND"})
        if (!files.contains(required)) throw std::runtime_error(std::string("The Ultimate ISO is missing ")+required+".");
    if (!game || !wing) throw std::runtime_error("The Ultimate ISO needs both XUSD.Z and WING.Z.");
    // The existing runtime's WinG layout uses the four system files above.
    files.erase("DVA.386");
    return files;
}
