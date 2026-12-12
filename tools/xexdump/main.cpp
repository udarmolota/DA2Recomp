// xexdump: decrypts and decompresses an Xbox 360 XEX2 (optionally applying a .xexp delta
// patch first) with XenonUtils, and writes:
//   <out>/image.bin  the loaded image (base .. base+size), import thunks replaced by
//                    XenonUtils' stub as XenonRecomp sees them
//   <out>/info.txt   base, size, entry, sections and import records
//   <out>/patched.xex (only with a patch) the patched XEX that was loaded
// The info.txt format matches what DAO's scripts/ppc.py parses ("section", "thunk").
//
// usage: xexdump <default.xex> <out dir> [default.xexp]

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <unordered_map>
#include <vector>

#include <image.h>
#include <xex.h>
#include <xex_patcher.h>

extern std::unordered_map<size_t, const char*> XamExports;
extern std::unordered_map<size_t, const char*> XboxKernelExports;

static std::vector<uint8_t> ReadAll(const std::filesystem::path& path)
{
    std::ifstream f(path, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {});
}

static bool WriteAll(const std::filesystem::path& path, const void* data, size_t size)
{
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(data), size);
    return bool(f);
}

int main(int argc, char* argv[])
{
    if (argc < 3)
    {
        std::fprintf(stderr, "usage: xexdump <default.xex> <out dir> [default.xexp]\n");
        return 2;
    }

    std::vector<uint8_t> xex = ReadAll(argv[1]);
    if (xex.empty())
    {
        std::fprintf(stderr, "cannot read %s\n", argv[1]);
        return 1;
    }
    std::filesystem::path out = argv[2];
    std::filesystem::create_directories(out);

    if (argc > 3)
    {
        std::vector<uint8_t> patch = ReadAll(argv[3]);
        std::vector<uint8_t> patched;
        auto result = XexPatcher::apply(xex.data(), xex.size(), patch.data(), patch.size(), patched, false);
        if (result != XexPatcher::Result::Success)
        {
            std::fprintf(stderr, "patch failed: result %d\n", int(result));
            return 1;
        }
        WriteAll(out / "patched.xex", patched.data(), patched.size());
        xex = std::move(patched);
    }

    Image image = Xex2LoadImage(xex.data(), xex.size());
    if (!image.data)
    {
        std::fprintf(stderr, "Xex2LoadImage failed\n");
        return 1;
    }
    // Basic compression yields sum(data+zero) bytes, possibly less than image.size
    // (as DAORecomp's kernel/module.cpp): copy what was loaded, zero-fill the rest.
    size_t valid = image.size;
    if (const auto* ffi = reinterpret_cast<const Xex2OptFileFormatInfo*>(getOptHeaderPtr(xex.data(), XEX_HEADER_FILE_FORMAT_INFO));
        ffi && ffi->compressionType == XEX_COMPRESSION_BASIC)
    {
        auto* blocks = reinterpret_cast<const Xex2FileBasicCompressionBlock*>(ffi + 1);
        const size_t n = (ffi->infoSize / sizeof(Xex2FileBasicCompressionInfo)) - 1;
        valid = 0;
        for (size_t i = 0; i < n; i++)
            valid += blocks[i].dataSize + blocks[i].zeroSize;
    }
    std::vector<uint8_t> full(image.size, 0);
    std::memcpy(full.data(), image.data.get(), std::min<size_t>(valid, image.size));
    std::fprintf(stderr, "image 0x%X bytes, 0x%zX loaded, rest zero-filled\n", image.size, valid);
    if (!WriteAll(out / "image.bin", full.data(), full.size()))
    {
        std::fprintf(stderr, "writing image.bin failed (size 0x%X)\n", image.size);
        return 1;
    }

    FILE* info = std::fopen((out / "info.txt").string().c_str(), "w");
    std::fprintf(info, "base 0x%08zX\nsize 0x%08X\nentry 0x%08zX\n", image.base, image.size, image.entry_point);
    for (const auto& s : image.sections)
    {
        std::fprintf(info, "section %s %s 0x%08zX 0x%08X\n", s.name.c_str(),
            (s.flags & SectionFlags_Code) ? "code" : "data", s.base, s.size);
    }

    // Import records, walked the way Xex2LoadImage does. Variable records keep their
    // (byte-swapped) ordinal word; function thunks were overwritten with the stub, so
    // their names come from the symbol table the loader filled.
    static const uint32_t kStub[4] = { 0x00000060, 0x00000060, 0x00000060, 0x2000804E };
    auto* imports = reinterpret_cast<const Xex2ImportHeader*>(getOptHeaderPtr(xex.data(), XEX_HEADER_IMPORT_LIBRARIES));
    if (imports)
    {
        std::vector<std::string> libs;
        const char* strings = reinterpret_cast<const char*>(imports + 1);
        size_t offset = 0;
        for (uint32_t i = 0; i < imports->numImports; i++)
        {
            libs.emplace_back(strings + offset);
            offset += ((libs.back().size() + 1) + 3) & ~size_t(3);
        }
        auto* library = reinterpret_cast<const Xex2ImportLibrary*>(
            reinterpret_cast<const char*>(imports) + sizeof(Xex2ImportHeader) + imports->sizeOfStringTable);
        for (size_t li = 0; li < libs.size(); li++)
        {
            const auto* names = libs[li] == "xam.xex" ? &XamExports
                : libs[li] == "xboxkrnl.exe" ? &XboxKernelExports : nullptr;
            std::fprintf(info, "library %s version 0x%08X min 0x%08X records %u\n", libs[li].c_str(),
                uint32_t(library->version), uint32_t(library->minVersion), uint32_t(library->numberOfImports));
            auto* descriptors = reinterpret_cast<const Xex2ImportDescriptor*>(library + 1);
            for (uint32_t im = 0; im < library->numberOfImports; im++)
            {
                uint32_t va = descriptors[im].firstThunk;
                const uint8_t* p = static_cast<const uint8_t*>(image.Find(va));
                if (!p)
                {
                    std::fprintf(info, "record %s 0x%08X unmapped\n", libs[li].c_str(), va);
                    continue;
                }
                if (std::memcmp(p, kStub, sizeof(kStub)) == 0)
                {
                    auto sym = image.symbols.find(va);
                    const char* name = sym != image.symbols.end() ? sym->name.c_str() : "?";
                    std::fprintf(info, "thunk 0x%08X %s %s\n", va, name, libs[li].c_str());
                }
                else
                {
                    uint32_t word;
                    std::memcpy(&word, p, 4); // already host order (the loader swapped it)
                    uint32_t ordinal = word & 0xFFFF, type = word >> 24;
                    const char* name = "?";
                    if (names)
                    {
                        auto it = names->find(ordinal);
                        if (it != names->end())
                            name = it->second;
                    }
                    std::fprintf(info, "variable 0x%08X %s ordinal 0x%03X type %u %s\n", va, libs[li].c_str(),
                        ordinal, type, name);
                }
            }
            library = reinterpret_cast<const Xex2ImportLibrary*>(
                reinterpret_cast<const char*>(library + 1) + library->numberOfImports * sizeof(Xex2ImportDescriptor));
        }
    }
    std::fclose(info);
    std::printf("image 0x%08zX size 0x%08X entry 0x%08zX, %zu sections -> %s\n", image.base, image.size,
        image.entry_point, image.sections.size(), out.string().c_str());
    return 0;
}
