// SPDX-License-Identifier: GPL-3.0-only
// Inspect PE resources as data; never execute the target binaries.
#include <windows.h>
#include <shlobj.h>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>
#include <vector>
#include "../src/resource_ids.h"

namespace {
using Bytes = std::vector<unsigned char>;
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
std::uint16_t u16(const Bytes& data, std::size_t offset) {
    require(offset <= data.size() && data.size() - offset >= 2, "truncated word");
    return static_cast<std::uint16_t>(data[offset] | (static_cast<unsigned>(data[offset+1]) << 8));
}
std::uint32_t u32(const Bytes& data, std::size_t offset) {
    return static_cast<std::uint32_t>(u16(data, offset)) |
           (static_cast<std::uint32_t>(u16(data, offset+2)) << 16);
}
Bytes read_ico(const wchar_t* path) {
    std::ifstream input(std::filesystem::path(path), std::ios::binary);
    require(input.is_open(), "cannot open source ICO");
    Bytes data((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    require(!input.bad(), "cannot read source ICO");
    require(u16(data, 0) == 0 && u16(data, 2) == 1, "invalid ICO");
    require(u16(data, 4) != 0 && data.size() >= 6u + 16u * u16(data, 4), "invalid ICO directory");
    return data;
}
struct Module {
    HMODULE handle;
    explicit Module(const wchar_t* path) : handle(LoadLibraryExW(path, nullptr,
        LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE)) {
        require(handle != nullptr, "cannot map EXE resources");
    }
    ~Module() { FreeLibrary(handle); }
    Module(const Module&) = delete;
    Module& operator=(const Module&) = delete;
};
Bytes resource(HMODULE module, LPCWSTR type, WORD id) {
    auto info = FindResourceW(module, MAKEINTRESOURCEW(id), type);
    require(info != nullptr, "missing icon resource");
    const auto size = SizeofResource(module, info);
    auto loaded = LoadResource(module, info);
    require(loaded != nullptr && size != 0, "cannot load icon resource");
    auto data = static_cast<const unsigned char*>(LockResource(loaded));
    require(data != nullptr, "cannot access icon resource");
    return Bytes(data, data + size);
}
struct Groups { unsigned count{}; bool expected{}; };
BOOL CALLBACK enum_groups(HMODULE, LPCWSTR, LPWSTR name, LONG_PTR parameter) {
    auto& groups = *reinterpret_cast<Groups*>(parameter);
    ++groups.count;
    if (IS_INTRESOURCE(name) && reinterpret_cast<ULONG_PTR>(name) == IDI_ZENCORE)
        groups.expected = true;
    return TRUE;
}
void verify(const Bytes& ico, const wchar_t* exe) {
    Module module(exe);
    Groups groups;
    require(EnumResourceNamesW(module.handle, RT_GROUP_ICON, enum_groups,
        reinterpret_cast<LONG_PTR>(&groups)) != FALSE, "no icon groups");
    require(groups.count == 1 && groups.expected, "unexpected icon group(s)");
    const auto group = resource(module.handle, RT_GROUP_ICON, IDI_ZENCORE);
    const auto count = u16(ico, 4);
    require(u16(group, 0) == 0 && u16(group, 2) == 1 &&
            u16(group, 4) == count && group.size() == 6u + 14u * count,
            "icon group directory differs from ICO");
    // Match by payload rather than ordering. RC may assign different internal
    // image IDs or normalize the directory's planes/bit-depth fields.
    std::vector<bool> matched(count);
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t entry = 6 + 14 * i;
        const auto image = resource(module.handle, RT_ICON, u16(group, entry + 12));
        require(image.size() == u32(group, entry + 8), "icon resource size mismatch");
        bool found = false;
        for (std::size_t j = 0; j < count; ++j) {
            if (matched[j]) continue;
            const std::size_t source = 6 + 16 * j;
            const std::size_t size = u32(ico, source + 8);
            const std::size_t offset = u32(ico, source + 12);
            require(offset <= ico.size() && size <= ico.size() - offset, "invalid ICO image bounds");
            if (ico[source] == group[entry] && ico[source+1] == group[entry+1] &&
                size == image.size() && std::equal(image.begin(), image.end(), ico.data()+offset)) {
                matched[j] = true;
                found = true;
                break;
            }
        }
        require(found, "embedded icon image differs from source ICO");
    }
    std::wcout << L"Embedded icon OK: " << exe << L" (" << count << L" images)\n";
}
}
int wmain(int argc, wchar_t** argv) {
    try {
        if (argc != 3 && argc != 4) throw std::runtime_error("usage: icon-tests ICO GUI [--notify]");
        const bool notify = argc == 4 && std::wstring_view(argv[3]) == L"--notify";
        require(argc == 3 || notify, "unknown option");
        const auto ico = read_ico(argv[1]);
        verify(ico, argv[2]);
        if (notify) {
            // Target only these rebuilt files; do not clear the global icon
            // cache, restart Explorer or change file associations.
            for (int i = 2; i < 3; ++i) {
                const auto path = std::filesystem::absolute(argv[i]);
                SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW | SHCNF_FLUSHNOWAIT,
                               path.c_str(), nullptr);
            }
            std::wcout << L"Explorer notified of updated EXE files.\n";
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Icon verification failed: " << e.what() << '\n';
        return 1;
    }
}
