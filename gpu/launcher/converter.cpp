// SPDX-FileCopyrightText: Copyright 2026 bbport contributors
// SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// bbport's scripts/prepare.py, link_modules.py, import_scopes.py and content_profile.py in C++, so
// that a player needs no Python. Every offset is checked before use: the files come from outside.
#include "launcher/converter.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <map>
#include <optional>
#include <stdexcept>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace Converter {
namespace {
namespace fs = std::filesystem;
using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using s64 = std::int64_t;
using Bytes = std::vector<u8>;

/// Raised when the output's layout or content changes: the game is then converted again.
constexpr char Revision[] = "LuminesRecomp converter 1";
constexpr char TitleId[] = "CUSA11624";
constexpr char Version[] = "01.05";
/// The executable's memory image (not the file: dumps wrap it differently).
constexpr char ImageHash[] = "20f4aa50f14c3497007be6fc977f55045bce661e17af02c253345eebbc1562a2";
constexpr u64 MaxImage = 512ull << 20;

/// Linked in this order. The first two are started before the game, as the PS4's dynamic linker
/// does; the others when the game loads them (src/runtime_modules.c).
constexpr std::array ModuleFiles{
    "sce_module/libc.prx",
    "sce_module/libSceFios2.prx",
    "Media/Modules/Il2CppUserAssemblies.prx",
    "Media/Modules/PS4Util.prx",
    "Media/Plugins/SavedGames.prx",
    "Media/Plugins/PS4sceSystemServiceParamGetInt_plugin.prx",
    "sce_module/libSceNpToolkit2.prx",
    "Media/Plugins/UnityNpToolkit2.prx",
};
constexpr std::size_t Started = 2;

[[noreturn]] void Fail(const std::string& what) {
    throw std::runtime_error(what);
}

const u8* Span(const Bytes& data, u64 offset, u64 size) {
    if (offset > data.size() || size > data.size() - offset) {
        Fail("a file is cut short or damaged");
    }
    return data.data() + offset;
}

template <typename T>
T Get(const Bytes& data, u64 offset) {
    T value;
    std::memcpy(&value, Span(data, offset, sizeof(T)), sizeof(T));
    return value;
}

template <typename T>
void Put(Bytes& data, u64 offset, T value) {
    std::memcpy(const_cast<u8*>(Span(data, offset, sizeof(T))), &value, sizeof(T));
}

Bytes ReadFile(const fs::path& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto name = path.filename().string();
    if (!file) {
        Fail(name + " is missing or cannot be read");
    }
    const auto size = file.tellg();
    if (size < 0 || u64(size) > MaxImage) {
        Fail(name + " is too large");
    }
    Bytes data(static_cast<std::size_t>(size));
    file.seekg(0);
    if (!data.empty() && !file.read(reinterpret_cast<char*>(data.data()), size)) {
        Fail(name + " cannot be read");
    }
    return data;
}

std::string Sha256(const Bytes& data) {
    static constexpr std::array<u32, 64> K{
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    std::array<u32, 8> h{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                         0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    const auto rotate = [](u32 v, int n) { return (v >> n) | (v << (32 - n)); };
    const auto block = [&](const u8* p) {
        std::array<u32, 64> w;
        for (int i = 0; i < 16; ++i) {
            w[i] = u32(p[i * 4]) << 24 | u32(p[i * 4 + 1]) << 16 | u32(p[i * 4 + 2]) << 8 | p[i * 4 + 3];
        }
        for (int i = 16; i < 64; ++i) {
            w[i] = w[i - 16] + (rotate(w[i - 15], 7) ^ rotate(w[i - 15], 18) ^ (w[i - 15] >> 3)) + w[i - 7] +
                   (rotate(w[i - 2], 17) ^ rotate(w[i - 2], 19) ^ (w[i - 2] >> 10));
        }
        auto v = h;
        for (int i = 0; i < 64; ++i) {
            const u32 a = v[7] + (rotate(v[4], 6) ^ rotate(v[4], 11) ^ rotate(v[4], 25)) +
                          ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
            const u32 b = (rotate(v[0], 2) ^ rotate(v[0], 13) ^ rotate(v[0], 22)) +
                          ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            v = {a + b, v[0], v[1], v[2], v[3] + a, v[4], v[5], v[6]};
        }
        for (int i = 0; i < 8; ++i) {
            h[i] += v[i];
        }
    };
    const std::size_t whole = data.size() / 64 * 64;
    for (std::size_t at = 0; at < whole; at += 64) {
        block(data.data() + at);
    }
    std::array<u8, 128> tail{};
    const std::size_t rest = data.size() - whole, length = rest < 56 ? 64 : 128;
    if (rest) {
        std::memcpy(tail.data(), data.data() + whole, rest);
    }
    tail[rest] = 0x80;
    for (int i = 0; i < 8; ++i) {
        tail[length - 1 - i] = u8(u64(data.size()) * 8 >> (8 * i));
    }
    for (std::size_t at = 0; at < length; at += 64) {
        block(tail.data() + at);
    }
    std::string text;
    for (const u32 word : h) {
        for (int i = 28; i >= 0; i -= 4) {
            text += "0123456789abcdef"[word >> i & 15];
        }
    }
    return text;
}

struct Segment {
    u32 type, flags;
    u64 offset, vaddr, paddr, filesz, memsz, align;
};
static_assert(sizeof(Segment) == 56);

struct Elf {
    Bytes data;
    u64 entry{};
    std::vector<Segment> segments;

    const Segment* Find(u32 type) const {
        const auto it = std::ranges::find(segments, type, &Segment::type);
        return it == segments.end() ? nullptr : &*it;
    }
    const Segment& Need(u32 type) const {
        const Segment* segment = Find(type);
        return segment ? *segment : (Fail("a program header is missing"), segments.front());
    }
};

constexpr u32 Load = 1, Dynamic = 2, Tls = 7, SceDynlib = 0x61000000, SceProcParam = 0x61000001, SceRelro = 0x61000010,
              EhFrameHdr = 0x6474e550;

/// Plain ELF, or a SELF whose segments are not encrypted.
Elf ParseSelf(const Bytes& file, const std::string& name) {
    Elf elf;
    const bool plain = std::memcmp(Span(file, 0, 4), "\x7f"
                                                     "ELF",
                                   4) == 0;
    if (!plain && std::memcmp(Span(file, 0, 4), "\x4f\x15\x3d\x1d", 4) != 0) {
        Fail(name + " is neither a SELF nor an ELF file: the dump is encrypted or damaged");
    }
    const u64 count = plain ? 0 : Get<u16>(file, 24), base = plain ? 0 : 32 + count * 32;
    if (std::memcmp(Span(file, base, 7), "\x7f"
                                         "ELF\x02\x01\x01",
                    7) != 0 ||
        Get<u16>(file, base + 18) != 62) {
        Fail(name + " is not a PS4 executable");
    }
    elf.entry = Get<u64>(file, base + 24);
    const u64 headers = Get<u64>(file, base + 32), number = Get<u16>(file, base + 56);
    if (Get<u16>(file, base + 54) != sizeof(Segment) || !number || number >= 256 || headers > file.size()) {
        Fail(name + ": unsupported program headers");
    }
    u64 end = headers + number * sizeof(Segment);
    for (u64 i = 0; i < number; ++i) {
        elf.segments.push_back(Get<Segment>(file, base + headers + i * sizeof(Segment)));
        const Segment& s = elf.segments.back();
        if (s.offset > MaxImage || s.filesz > MaxImage || s.vaddr > MaxImage || s.memsz > MaxImage) {
            Fail(name + ": a segment is too large");
        }
        end = std::max(end, s.offset + s.filesz);
    }
    if (end > MaxImage) {
        Fail(name + " is too large");
    }
    if (plain) {
        elf.data.assign(Span(file, 0, end), Span(file, 0, end) + end);
        return elf;
    }
    elf.data.resize(end);
    std::vector<std::pair<u64, u64>> covered{{0, headers + number * sizeof(Segment)}};
    std::memcpy(elf.data.data(), Span(file, base, covered[0].second), covered[0].second);
    for (u64 i = 0; i < count; ++i) {
        const u64 flags = Get<u64>(file, 32 + i * 32), offset = Get<u64>(file, 40 + i * 32),
                  size = Get<u64>(file, 48 + i * 32), memory = Get<u64>(file, 56 + i * 32);
        if (!(flags & 0x800)) {
            continue;
        }
        if (flags & 10) {
            Fail(name + " is still encrypted: this needs a decrypted dump");
        }
        const u64 index = flags >> 20 & 4095;
        if (index >= elf.segments.size() || size != elf.segments[index].filesz || size != memory) {
            Fail(name + ": unsupported segment layout");
        }
        const Segment& s = elf.segments[index];
        std::copy_n(Span(file, offset, size), size, elf.data.data() + s.offset);
        covered.emplace_back(s.offset, s.offset + size);
    }
    for (const Segment& s : elf.segments) {
        const bool there = std::ranges::any_of(
            covered, [&](const auto& c) { return c.first <= s.offset && s.offset + s.filesz <= c.second; });
        if (s.filesz && !there && (s.type == Load || s.type == Dynamic || s.type == SceDynlib || s.type == SceRelro)) {
            Fail(name + ": a part of the file is missing");
        }
    }
    return elf;
}

/// The library and module numbers in "NID#library#module".
std::string EncodeId(u64 value) {
    static constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+-";
    std::string text(1, alphabet[value & 63]);
    while (value >>= 6) {
        text.insert(text.begin(), alphabet[value & 63]);
    }
    return text;
}

using Named = std::pair<std::string, u64>;                 ///< a library or module: name, version
using Identity = std::tuple<std::string, Named, Named>;    ///< NID, library, module
using Table = std::map<std::string, Named>;                ///< by encoded number

struct Symbol {
    std::string name;
    u8 type, binding;
    u16 section;
    u64 value, size;
    std::optional<Identity> identity;
};

struct Reloc {
    u64 target;
    u32 kind, symbol;
    s64 addend;
};

struct Module {
    Elf elf;
    std::map<u64, u64> tags;
    Table libraries, modules;
    std::vector<Symbol> symbols;
    std::vector<Reloc> relocs;

    std::optional<Identity> IdentityOf(const std::string& name) const {
        const auto a = name.find('#'), b = a == name.npos ? a : name.find('#', a + 1);
        if (b == name.npos || name.find('#', b + 1) != name.npos) {
            return std::nullopt;
        }
        const auto library = libraries.find(name.substr(a + 1, b - a - 1)), module = modules.find(name.substr(b + 1));
        if (library == libraries.end() || module == modules.end()) {
            Fail("an import names an unknown library");
        }
        return Identity{name.substr(0, a), library->second, module->second};
    }
    u64 Tag(u64 tag) const {
        const auto it = tags.find(tag);
        return it == tags.end() ? (Fail("a dynamic table entry is missing"), 0) : it->second;
    }
    /// In a segment that is loaded.
    bool Mapped(u64 address, u64 length) const {
        return std::ranges::any_of(elf.segments, [&](const Segment& s) {
            return (s.type == Load || s.type == SceRelro) && s.vaddr <= address && address <= s.vaddr + s.memsz &&
                   length <= s.vaddr + s.memsz - address;
        });
    }
    u64 MemorySize() const {
        u64 size = 0;
        for (const Segment& s : elf.segments) {
            if (s.type == Load || s.type == SceRelro) {
                size = std::max(size, s.vaddr + s.memsz);
            }
        }
        return size;
    }
    void Place(Bytes& image, u64 base) const {
        for (const Segment& s : elf.segments) {
            if (s.type != Load && s.type != SceRelro) {
                continue;
            }
            if (s.filesz > s.memsz) {
                Fail("a segment is larger in the file than in memory");
            }
            const u8* from = Span(elf.data, s.offset, s.filesz);
            Span(image, base + s.vaddr, s.memsz);
            std::copy_n(from, s.filesz, image.data() + base + s.vaddr);
        }
    }
};

Module ParseModule(const Bytes& file, const std::string& name) {
    Module m;
    m.elf = ParseSelf(file, name);
    const Segment &dynamic = m.elf.Need(Dynamic), &lib = m.elf.Need(SceDynlib);
    std::vector<std::pair<u64, u64>> entries;
    for (u64 at = dynamic.offset; at + 16 <= dynamic.offset + dynamic.filesz; at += 16) {
        const u64 tag = Get<u64>(m.elf.data, at);
        if (!tag) {
            break;
        }
        entries.emplace_back(tag, Get<u64>(m.elf.data, at + 8));
        m.tags[tag] = entries.back().second;
    }
    const u8* blob_at = Span(m.elf.data, lib.offset, lib.filesz);
    const Bytes blob(blob_at, blob_at + lib.filesz);
    const u64 strings_size = m.Tag(0x61000037);
    const u8* strings = Span(blob, m.Tag(0x61000035), strings_size);
    const auto string = [&](u64 offset) {
        if (offset >= strings_size || !std::memchr(strings + offset, 0, strings_size - offset)) {
            Fail("a name is outside its table");
        }
        return std::string(reinterpret_cast<const char*>(strings + offset));
    };
    for (const auto& [tag, value] : entries) {
        const bool library = tag == 0x61000013 || tag == 0x61000015, module = tag == 0x6100000d || tag == 0x6100000f;
        if (library || module) {
            Table& table = library ? m.libraries : m.modules;
            const Named named{string(value & 0xffffffff), value >> 32 & 65535};
            const auto [it, added] = table.emplace(EncodeId(value >> 48), named);
            if (!added && it->second != named) {
                Fail("two libraries have the same number");
            }
        }
    }
    const u64 symbols = m.Tag(0x61000039), symbols_size = m.Tag(0x6100003f);
    Span(blob, symbols, symbols_size);
    for (u64 at = symbols; at + 24 <= symbols + symbols_size; at += 24) {
        Symbol s{.name = string(Get<u32>(blob, at)),
                 .type = u8(Get<u8>(blob, at + 4) & 15),
                 .binding = u8(Get<u8>(blob, at + 4) >> 4),
                 .section = Get<u16>(blob, at + 6),
                 .value = Get<u64>(blob, at + 8),
                 .size = Get<u64>(blob, at + 16),
                 .identity = {}};
        if (!s.name.empty()) {
            s.identity = m.IdentityOf(s.name);
        }
        m.symbols.push_back(std::move(s));
    }
    for (const auto& [where, length] : {std::pair{0x61000029, 0x6100002d}, std::pair{0x6100002f, 0x61000031}}) {
        const u64 table = m.Tag(where), size = m.Tag(length);
        Span(blob, table, size);
        for (u64 at = table; at + 24 <= table + size; at += 24) {
            const u64 info = Get<u64>(blob, at + 8);
            m.relocs.push_back({Get<u64>(blob, at), u32(info), u32(info >> 32), Get<s64>(blob, at + 16)});
            if (m.relocs.back().symbol >= m.symbols.size()) {
                Fail("a relocation names an unknown symbol");
            }
        }
    }
    return m;
}

/// `mov r64, fs:[0]` (the thread pointer) becomes gs: the host's C library owns fs.
void PatchThreadPointer(Bytes& image, const Elf& elf, u64 base) {
    for (const Segment& s : elf.segments) {
        if (s.type != Load || !(s.flags & 1) || s.filesz < 9) {
            continue;
        }
        u8* const code = const_cast<u8*>(Span(image, base + s.vaddr, s.filesz));
        for (u64 i = 0; i + 9 <= s.filesz; ++i) {
            u8* const p = code + i;
            if (p[0] == 0x64 && (p[1] & 0xfb) == 0x48 && p[2] == 0x8b && (p[3] & 0xc7) == 0x04 && p[4] == 0x25 &&
                !p[5] && !p[6] && !p[7] && !p[8]) {
                p[0] = 0x65;
                i += 8;
            }
        }
    }
}

std::string Hex(u64 value) {
    char text[20];
    std::snprintf(text, sizeof(text), "%llx", static_cast<unsigned long long>(value));
    return text;
}

/// "<.eh_frame_hdr> <.eh_frame> <its size> <code> <code size>" for the game's own C++ unwinder.
std::string UnwindTables(const Bytes& image, const Elf& elf, u64 base) {
    const auto code = std::ranges::find_if(elf.segments, [](const Segment& s) { return s.type == Load && s.flags & 1; });
    if (code == elf.segments.end()) {
        Fail("an executable has no code");
    }
    const u64 start = base + code->vaddr;
    const std::string rest = " " + Hex(start) + " " + Hex(code->memsz);
    const auto header = std::ranges::find_if(elf.segments,
                                             [](const Segment& s) { return s.type == EhFrameHdr && s.memsz; });
    if (header == elf.segments.end()) {
        return "0 0 0" + rest;
    }
    const u64 at = base + header->vaddr;
    if (Get<u8>(image, at) != 1 || Get<u8>(image, at + 1) != 0x1b) {
        Fail("unsupported unwind table");
    }
    const u64 frame = at + 4 + s64(Get<std::int32_t>(image, at + 4));
    const u64 size = frame < at ? at - frame : start + code->memsz - frame;
    return Hex(at) + " " + Hex(frame) + " " + Hex(size) + rest;
}

/// The runtime's tables were written against Bloodborne 1.09: an import is spelled with that
/// executable's numbers for the libraries and modules it has, and NID#library for the others.
const std::map<std::string, std::string> LibraryNumbers{
    {"libSceAjm", "N"}, {"libSceAppContent", "c"}, {"libSceAudioIn", "Y"}, {"libSceAudioOut", "G"},
    {"libSceAvPlayer", "m"}, {"libSceCommonDialog", "Z"}, {"libSceFios2", "F"}, {"libSceGameLiveStreaming", "e"},
    {"libSceGnmDriver", "B"}, {"libSceHttp", "K"}, {"libSceImeDialog", "b"}, {"libSceMouse", "U"},
    {"libSceMsgDialog", "j"}, {"libSceNet", "E"}, {"libSceNetCtl", "J"}, {"libSceNpAuth", "X"},
    {"libSceNpCommerce", "k"}, {"libSceNpCommon", "Q"}, {"libSceNpManager", "R"}, {"libSceNpMatching2", "P"},
    {"libSceNpProfileDialog", "h"}, {"libSceNpScore", "o"}, {"libSceNpSignaling", "T"}, {"libSceNpTrophy", "l"},
    {"libSceNpUtility", "S"}, {"libSceNpWebApi", "W"}, {"libScePad", "A"}, {"libScePlayGo", "n"},
    {"libScePosix", "I"}, {"libSceRtc", "H"}, {"libSceSaveData", "O"}, {"libSceSaveDataDialog", "d"},
    {"libSceScreenShot", "g"}, {"libSceSsl", "L"}, {"libSceSysmodule", "M"}, {"libSceSystemService", "V"},
    {"libSceUserService", "D"}, {"libSceVideoOut", "C"}, {"libSceVideoRecording", "f"}, {"libSceVoice", "i"},
    {"libSceWebBrowserDialog", "a"}, {"libc", "q"}, {"libkernel", "p"},
};
const std::map<std::string, std::string> ModuleNumbers{
    {"libSceAjm", "O"}, {"libSceAppContentUtil", "d"}, {"libSceAudioIn", "Z"}, {"libSceAudioOut", "H"},
    {"libSceAvPlayer", "n"}, {"libSceCommonDialog", "a"}, {"libSceFios2", "G"}, {"libSceGameLiveStreaming", "f"},
    {"libSceGnmDriver", "C"}, {"libSceHttp", "L"}, {"libSceImeDialog", "c"}, {"libSceMouse", "V"},
    {"libSceMsgDialog", "k"}, {"libSceNet", "F"}, {"libSceNetCtl", "K"}, {"libSceNpAuth", "Y"},
    {"libSceNpCommerce", "l"}, {"libSceNpCommon", "R"}, {"libSceNpManager", "S"}, {"libSceNpMatching2", "Q"},
    {"libSceNpProfileDialog", "i"}, {"libSceNpScore", "p"}, {"libSceNpSignaling", "U"}, {"libSceNpTrophy", "m"},
    {"libSceNpUtility", "T"}, {"libSceNpWebApi", "X"}, {"libScePad", "B"}, {"libScePlayGo", "o"}, {"libSceRtc", "I"},
    {"libSceSaveData", "P"}, {"libSceSaveDataDialog", "e"}, {"libSceScreenShot", "h"}, {"libSceSsl", "M"},
    {"libSceSysmodule", "N"}, {"libSceSystemService", "W"}, {"libSceUserService", "E"}, {"libSceVideoOut", "D"},
    {"libSceVideoRecording", "g"}, {"libSceVoice", "j"}, {"libSceWebBrowserDialog", "b"}, {"libc", "q"},
    {"libkernel", "J"},
};

std::string Canonical(const std::string& name, const Module& main) {
    const auto a = name.find('#'), b = a == name.npos ? a : name.find('#', a + 1);
    if (b == name.npos || name.find('#', b + 1) != name.npos) {
        return name;
    }
    const auto l = main.libraries.find(name.substr(a + 1, b - a - 1)), m = main.modules.find(name.substr(b + 1));
    if (l == main.libraries.end() || m == main.modules.end()) {
        return name;
    }
    const auto library = LibraryNumbers.find(l->second.first), module = ModuleNumbers.find(m->second.first);
    if (library != LibraryNumbers.end() && module != ModuleNumbers.end()) {
        return name.substr(0, a) + "#" + library->second + "#" + module->second;
    }
    return name.substr(0, a) + "#" + l->second.first;
}

struct OutReloc {
    u64 target, kind;
    s64 value, addend;
};
struct OutSegment {
    u64 address, size, flags;
};

class Linker {
public:
    Linker(const Game& game_, const std::function<void(float)>& progress_) : game{game_}, progress{progress_} {}

    void Link() {
        const Module main = ParseModule(ReadFile(game.folder / "eboot.bin"), "eboot.bin");
        const u64 size = main.MemorySize();
        if (!size || size > MaxImage || !main.Mapped(main.elf.entry, 1)) {
            Fail("eboot.bin has no valid memory image");
        }
        image.resize(size);
        main.Place(image, 0);
        if (Sha256(image) != ImageHash) {
            Fail("eboot.bin is not the one of Lumines Remastered 1.05 (CUSA11624). This port changes the game's code in "
                 "places, so it only runs that version");
        }
        entry = main.elf.entry;
        for (const Segment& s : main.elf.segments) {
            if (s.type == Load || s.type == SceRelro) {
                segments.push_back({s.vaddr, s.memsz, s.flags});
            }
        }
        MainRelocations(main);
        PatchThreadPointer(image, main.elf, 0);
        Progress(1);
        for (std::size_t i = 0; i < ModuleFiles.size(); ++i) {
            AddModule(i);
            Progress(2 + i);
        }
        Bind();
        if (const Segment* tls = main.elf.Find(Tls)) {
            if (tls->filesz > tls->memsz || tls->memsz > (1 << 20) || tls->vaddr + tls->filesz > size) {
                Fail("eboot.bin: unsupported thread data");
            }
            main_tls = {tls->vaddr, tls->filesz, tls->memsz, tls->align};
        }
        proc_param = main.elf.Need(SceProcParam).vaddr;
        for (std::string& name : names) {
            name = Canonical(name, main);
            if (name.size() >= 128) {
                Fail("an import's name is too long");
            }
        }
        list = "P " + UnwindTables(image, main.elf, 0) + " eboot.bin\n" + list + exports_list;
    }

    void Write(const fs::path& out) const {
        std::ofstream file(out / "boot-linked.bin", std::ios::binary);
        const auto put = [&](const auto&... values) {
            (file.write(reinterpret_cast<const char*>(&values), sizeof(values)), ...);
        };
        file.write("BBPROBE5", 8);
        put(u64(image.size()), entry, u64(segments.size()), u64(relocs.size()), u64(names.size()), u64(1), proc_param,
            main_tls, u64(table.size()));
        for (const auto& row : table) {
            put(row);
        }
        put(u64(bindings.size()));
        for (const auto& binding : bindings) {
            put(binding);
        }
        for (const OutSegment& segment : segments) {
            put(segment);
        }
        for (const std::string& name : names) {
            std::array<char, 128> text{};
            std::ranges::copy(name, text.begin());
            put(text);
        }
        for (const OutReloc& reloc : relocs) {
            put(reloc);
        }
        file.write(reinterpret_cast<const char*>(image.data()), std::streamsize(image.size()));
        std::ofstream modules(out / "modules.txt", std::ios::binary);
        modules << list;
        if (!file.flush() || !modules.flush()) {
            Fail("the converted files cannot be written: is the disk full?");
        }
    }

private:
    void Progress(std::size_t step) const {
        if (progress) {
            progress(float(step) / float(ModuleFiles.size() + 2));
        }
    }

    std::size_t Import(const std::string& name) {
        names.push_back(name);
        return names.size() - 1;
    }

    /// Relocation of kind 1, 6 or 7 (a symbol's address): null when it is not an import.
    bool OwnSymbol(const Symbol& symbol, u64 target, s64 addend, u64 base) {
        if (!symbol.section) {
            return false;
        }
        if (symbol.section == 0xfff1) {
            Put<u64>(image, target, symbol.value + u64(addend));
        } else {
            relocs.push_back({target, 0, s64(base + symbol.value) + addend, 0});
        }
        return true;
    }
    void ImportReloc(const Symbol& symbol, u64 target, s64 addend, std::size_t index) {
        const u64 kind = symbol.type == 1 ? 2 : 1;
        if ((kind == 1 && addend) || addend < 0 || addend >= 4096) {
            Fail("unsupported import");
        }
        relocs.push_back({target, kind, s64(index), addend});
    }

    void MainRelocations(const Module& main) {
        std::unordered_map<u32, std::size_t> imports;
        for (const Reloc& r : main.relocs) {
            if (!main.Mapped(r.target, 8)) {
                Fail("eboot.bin: a relocation is outside the image");
            }
            if (r.kind == 8) {
                relocs.push_back({r.target, 0, r.addend, 0});
            } else if (r.kind == 1 || r.kind == 6 || r.kind == 7) {
                const Symbol& symbol = main.symbols[r.symbol];
                if (OwnSymbol(symbol, r.target, r.addend, 0)) {
                    continue;
                }
                auto it = imports.find(r.symbol);
                if (it == imports.end()) {
                    it = imports.emplace(r.symbol, Import(symbol.name)).first;
                    AddIdentity(symbol.identity, it->second);
                }
                ImportReloc(symbol, r.target, r.addend, it->second);
            } else {
                Fail("eboot.bin: unsupported relocation");
            }
        }
        for (const auto& [key, named] : main.libraries) {
            main_libraries[named] = key;
        }
        for (const auto& [key, named] : main.modules) {
            main_modules[named] = key;
        }
    }

    void AddIdentity(const std::optional<Identity>& identity, std::size_t index) {
        if (!identity) {
            return; // a plain name: the host's
        }
        if (const auto [it, added] = by_identity.emplace(*identity, index); added) {
            identities.push_back(*identity);
        } else {
            it->second = index;
        }
    }

    std::size_t Imported(const Symbol& symbol) {
        if (!symbol.identity) {
            Fail("an import has no library");
        }
        if (const auto it = by_identity.find(*symbol.identity); it != by_identity.end()) {
            return it->second;
        }
        const auto& [nid, library, module] = *symbol.identity;
        const auto l = main_libraries.find(library);
        const auto m = main_modules.find(module);
        const std::size_t index = Import(l != main_libraries.end() && m != main_modules.end()
                                             ? nid + "#" + l->second + "#" + m->second
                                             : nid + "#" + library.first);
        AddIdentity(symbol.identity, index);
        return index;
    }

    void AddModule(std::size_t number) {
        const std::string name = ModuleFiles[number];
        const Module m = ParseModule(ReadFile(game.folder / name), fs::path(name).filename().string());
        const u64 base = (u64(image.size()) + 65535) & ~u64(65535), size = m.MemorySize();
        if (base + size > MaxImage) {
            Fail("the linked image is too large");
        }
        image.resize(base + size);
        m.Place(image, base);
        for (const Segment& s : m.elf.segments) {
            if (s.type == Load || s.type == SceRelro) {
                segments.push_back({base + s.vaddr, s.memsz, s.flags});
            }
        }
        const auto tls = std::ranges::find_if(m.elf.segments, [](const Segment& s) { return s.type == Tls && s.memsz; });
        const bool has_tls = tls != m.elf.segments.end();
        if (has_tls && (tls->filesz > tls->memsz || !m.Mapped(tls->vaddr, tls->memsz))) {
            Fail(name + ": unsupported thread data");
        }
        const u64 tls_module = has_tls ? next_tls++ : 0;
        for (const Reloc& r : m.relocs) {
            if (!m.Mapped(r.target, 8)) {
                Fail(name + ": a relocation is outside the image");
            }
            const u64 target = base + r.target;
            const Symbol& symbol = m.symbols[r.symbol];
            if (r.kind == 8) {
                relocs.push_back({target, 0, s64(base) + r.addend, 0});
            } else if (r.kind == 16) {
                if (!symbol.name.empty() || symbol.type != 3 || r.addend || !tls_module) {
                    Fail(name + ": unsupported thread data");
                }
                Put<u64>(image, target, tls_module);
            } else if (r.kind == 1 || r.kind == 6 || r.kind == 7) {
                if (OwnSymbol(symbol, target, r.addend, base)) {
                    continue;
                }
                if (!symbol.identity && symbol.binding == 2) {
                    Put<u64>(image, target, 0); // weak and undefined (module_start, module_stop)
                } else {
                    ImportReloc(symbol, target, r.addend, Imported(symbol));
                }
            } else {
                Fail(name + ": unsupported relocation");
            }
        }
        for (const Symbol& s : m.symbols) {
            if (!s.section || (s.binding != 1 && s.binding != 2) || !s.identity || (s.type != 1 && s.type != 2)) {
                continue;
            }
            if (!m.Mapped(s.value, std::max<u64>(1, s.size))) {
                Fail(name + ": an export is outside the image");
            }
            const Export found{base + s.value, s.type == 1 ? 2u : 1u};
            if (!exports.emplace(*s.identity, found).second) {
                Fail(name + ": two exports have the same name");
            }
            by_nid[{std::get<0>(*s.identity), std::get<1>(*s.identity).first}].push_back(found);
            exports_list += "E " + std::to_string(number) + " " + std::get<0>(*s.identity) + " " + Hex(found.first) + "\n";
        }
        PatchThreadPointer(image, m.elf, base);
        const auto init = m.tags.find(12);
        const u64 start = base + (init == m.tags.end() ? 0 : init->second);
        table.push_back({base, size, start, has_tls ? base + tls->vaddr : 0, has_tls ? tls->memsz : 0,
                         has_tls ? tls->filesz : 0, tls_module});
        list += "M " + std::to_string(number) + (number < Started ? " 1 " : " 0 ") + Hex(base) + " " + Hex(size) + " " +
                Hex(start) + " " + UnwindTables(image, m.elf, base) + " " + name + "\n";
    }

    void Bind() {
        for (const Identity& identity : identities) {
            const auto it = exports.find(identity);
            std::optional<Export> found;
            if (it != exports.end()) {
                found = it->second;
            } else if (std::get<1>(identity).first == "libSceLibcInternal") {
                // Not shipped with games; libc.prx has the same functions.
                const auto same = by_nid.find({std::get<0>(identity), "libc"});
                if (same != by_nid.end() && same->second.size() == 1) {
                    found = same->second.front();
                }
            }
            if (found) {
                bindings.push_back({by_identity.at(identity), found->first, found->second});
            }
        }
    }

    using Export = std::pair<u64, u64>; ///< image offset, 1 function or 2 object
    const Game& game;
    const std::function<void(float)>& progress;
    Bytes image;
    u64 entry{}, proc_param{}, next_tls = 2;
    std::array<u64, 4> main_tls{};
    std::vector<OutSegment> segments;
    std::vector<OutReloc> relocs;
    std::vector<std::string> names;
    std::vector<std::array<u64, 7>> table;
    std::vector<std::array<u64, 3>> bindings;
    std::vector<Identity> identities; ///< of the imports, in order
    std::map<Identity, std::size_t> by_identity;
    std::map<Identity, Export> exports;
    std::map<std::pair<std::string, std::string>, std::vector<Export>> by_nid;
    std::map<Named, std::string> main_libraries, main_modules;
    std::string list, exports_list;
};

struct Sfo {
    std::map<std::string, std::string> texts;
    std::map<std::string, u32> numbers;
};

Sfo ReadSfo(const fs::path& path) {
    const Bytes data = ReadFile(path);
    if (std::memcmp(Span(data, 0, 4),
                    "\0"
                    "PSF",
                    4) != 0) {
        Fail("param.sfo is damaged");
    }
    const u64 keys = Get<u32>(data, 8), values = Get<u32>(data, 12), count = Get<u32>(data, 16);
    Sfo sfo;
    for (u64 i = 0; i < count; ++i) {
        const u64 at = 20 + i * 16, size = Get<u32>(data, at + 4), value = values + Get<u32>(data, at + 12);
        std::string key;
        for (u64 k = keys + Get<u16>(data, at); const char c = char(Get<u8>(data, k)); ++k) {
            key += c;
        }
        if (Get<u16>(data, at + 2) == 0x404) {
            sfo.numbers[key] = Get<u32>(data, value);
        } else {
            const auto* text = reinterpret_cast<const char*>(Span(data, value, size));
            sfo.texts[key] = std::string(text, strnlen(text, size));
        }
    }
    return sfo;
}

bool Holds(const fs::path& folder) {
    std::error_code ignored;
    return fs::is_regular_file(folder / "eboot.bin", ignored) &&
           fs::is_regular_file(folder / "sce_sys" / "param.sfo", ignored);
}
} // namespace

Found Find(const fs::path& chosen, Game& game, std::string& error) {
    std::error_code ignored;
    fs::path folder = fs::is_regular_file(chosen, ignored) ? chosen.parent_path() : chosen;
    std::vector<fs::path> look{folder};
    bool found = Holds(folder);
    for (int level = 0; level < 2 && !found; ++level) {
        std::vector<fs::path> below;
        for (const fs::path& at : look) {
            for (fs::directory_iterator it(at, ignored), end; it != end && !found; it.increment(ignored)) {
                if (it->is_directory(ignored)) {
                    below.push_back(it->path());
                    if (Holds(it->path())) {
                        folder = it->path();
                        found = true;
                    }
                }
            }
        }
        look = std::move(below);
    }
    if (!found) {
        error = "There is no game in this folder. Choose the folder of the extracted dump: it holds eboot.bin and sce_sys.";
        return Found::NoGame;
    }
    try {
        const Sfo sfo = ReadSfo(folder / "sce_sys" / "param.sfo");
        const auto text = [&](const char* key) {
            const auto it = sfo.texts.find(key);
            return it == sfo.texts.end() ? std::string{} : it->second;
        };
        game = {folder, text("TITLE"), text("TITLE_ID"), text("APP_VER")};
    } catch (const std::exception& e) {
        error = std::string("The game's description cannot be read: ") + e.what() + ".";
        return Found::NoGame;
    }
    if (game.title_id != TitleId || game.version != Version) {
        error = "This is " + (game.title.empty() ? "another game" : game.title) + " " + game.title_id + ", version " +
                game.version + ". The port needs Lumines Remastered " + TitleId + ", version " + Version + ".";
        return Found::OtherGame;
    }
    for (const char* name : ModuleFiles) {
        if (!fs::is_regular_file(folder / name, ignored)) {
            error = std::string("The dump is not complete: ") + name + " is missing.";
            return Found::NoGame;
        }
    }
    return Found::Yes;
}

bool Ready(const fs::path& out) {
    std::ifstream file(out / "converted.txt");
    std::string line;
    std::error_code ignored;
    return std::getline(file, line) && line == Revision && fs::is_regular_file(out / "boot-linked.bin", ignored) &&
           fs::is_regular_file(out / "modules.txt", ignored) && fs::is_regular_file(out / "content.bin", ignored);
}

bool Run(const Game& game, const fs::path& out, const std::function<void(float)>& progress, std::string& error) {
    try {
        fs::create_directories(out);
        std::error_code ignored;
        fs::remove(out / "converted.txt", ignored);
        Linker linker(game, progress);
        linker.Link();
        linker.Write(out);
        // The add-on content's profile: the full game, and the values param.sfo has for the game.
        const Sfo sfo = ReadSfo(game.folder / "sce_sys" / "param.sfo");
        std::array<u32, 5> content{3};
        for (u32 i = 1; i <= 4; ++i) {
            const auto it = sfo.numbers.find("USER_DEFINED_PARAM_" + std::to_string(i));
            content[i] = it == sfo.numbers.end() ? 0 : it->second;
        }
        std::ofstream file(out / "content.bin", std::ios::binary);
        file.write("BBCONT01", 8).write(reinterpret_cast<const char*>(content.data()), sizeof(content));
        file.close();
        std::ofstream done(out / "converted.txt");
        done << Revision << "\n";
        if (!file || !done.flush()) {
            Fail("the converted files cannot be written");
        }
        if (progress) {
            progress(1.f);
        }
        return true;
    } catch (const std::exception& e) {
        error = e.what();
        if (!error.empty()) {
            const bool file_name = error.substr(0, error.find(' ')).find('.') != error.npos;
            if (!file_name) {
                error[0] = char(std::toupper(static_cast<unsigned char>(error[0])));
            }
            error += ".";
        }
        return false;
    }
}

} // namespace Converter
