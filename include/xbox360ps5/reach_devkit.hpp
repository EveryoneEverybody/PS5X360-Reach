// SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace xbox360ps5::reach_devkit {
namespace fs = std::filesystem;
enum class Profile { unknown, retail, development };
inline uint32_t BE32(const std::vector<uint8_t>& data, size_t at) {
  return (uint32_t(data[at]) << 24) | (uint32_t(data[at + 1]) << 16) |
         (uint32_t(data[at + 2]) << 8) | uint32_t(data[at + 3]);
}
inline uint16_t BE16(const std::vector<uint8_t>& data, size_t at) {
  return uint16_t((uint16_t(data[at]) << 8) | data[at + 1]);
}
inline bool Fits(size_t offset, size_t length, size_t limit) {
  return offset <= limit && length <= limit - offset;
}
// Read only the clear XEX2 header. Never decrypt or load executable contents.
inline Profile Inspect(const fs::path& path) {
  std::ifstream f(path, std::ios::binary);
  std::vector<uint8_t> h(24);
  if (!f.read(reinterpret_cast<char*>(h.data()), 24) || BE32(h, 0) != 0x58455832)
    return Profile::unknown;
  const size_t header_size = BE32(h, 8), count = BE32(h, 20);
  if (header_size < 24 || header_size > (1u << 20) || count > 1024 ||
      !Fits(24, count * 8, header_size)) return Profile::unknown;
  h.resize(header_size);
  if (!f.read(reinterpret_cast<char*>(h.data() + 24),
              static_cast<std::streamsize>(header_size - 24))) return Profile::unknown;
  size_t execution = 0, imports = 0;
  for (size_t i = 0; i < count; ++i) {
    const size_t p = 24 + i * 8;
    const uint32_t key = BE32(h, p);
    if (key == 0x40006) {
      if (execution) return Profile::unknown;
      execution = BE32(h, p + 4);
      if (execution < 24 + count * 8 || !Fits(execution, 24, h.size()))
        return Profile::unknown;
    }
    if (key == 0x103FF) {
      if (imports) return Profile::unknown;
      imports = BE32(h, p + 4);
      if (imports < 24 + count * 8 || !Fits(imports, 12, h.size()))
        return Profile::unknown;
    }
  }
  // Deliberately scope automatic development behavior to Halo: Reach.
  if (!execution || BE32(h, execution + 12) != 0x4D53085B || !imports)
    return Profile::unknown;
  const size_t length = BE32(h, imports), strings_size = BE32(h, imports + 4);
  const size_t name_count = BE32(h, imports + 8);
  if (length < 12 || !Fits(imports, length, h.size()) ||
      strings_size > length - 12 || name_count > strings_size || name_count > 256)
    return Profile::unknown;
  const size_t strings_end = imports + 12 + strings_size;
  std::vector<std::string> names;
  size_t cursor = imports + 12;
  for (size_t i = 0; i < name_count; ++i) {
    const size_t first = cursor;
    while (cursor < strings_end && h[cursor]) ++cursor;
    if (cursor == strings_end || cursor == first) return Profile::unknown;
    std::string name(h.begin() + first, h.begin() + cursor);
    for (char& c : name) if (c >= 'A' && c <= 'Z') c = char(c + ('a' - 'A'));
    names.push_back(std::move(name));
    // Alignment is relative to the import string table.
    cursor = imports + 12 + ((cursor - (imports + 12) + 4) & ~size_t(3));
    if (cursor > strings_end) return Profile::unknown;
  }
  const size_t end = imports + length;
  bool xbdm = false;
  for (size_t at = strings_end; at < end;) {
    if (!Fits(at, 40, end)) return Profile::unknown;
    const size_t record_size = BE32(h, at);
    const size_t name_index = BE16(h, at + 36) & 255u;
    const size_t records = BE16(h, at + 38);
    if (record_size < 40 || !Fits(at, record_size, end) ||
        name_index >= names.size() || records * 4 > record_size - 40)
      return Profile::unknown;
    if (records && names[name_index] == "xbdm.xex") xbdm = true;
    at += record_size;
  }
  return xbdm ? Profile::development : Profile::retail;
}
inline bool NeedsDevelopment(const fs::path& path) {
  return !path.empty() && Inspect(path) == Profile::development;
}
// XamModule::LoadLoaderData consumes this file after Emulator::Setup.
// Peek at its length-prefixed host path beforehand without consuming it.
inline fs::path PeekLoaderHostPath(const fs::path& file) {
  std::ifstream f(file, std::ios::binary);
  uint8_t n[2]{};
  if (!f.read(reinterpret_cast<char*>(n), 2)) return {};
  const size_t length = size_t(n[0]) | (size_t(n[1]) << 8);
  if (!length || length > 4096) return {};
  std::string path(length, '\0');
  if (!f.read(path.data(), static_cast<std::streamsize>(length)) ||
      path.find('\0') != std::string::npos) return {};
#if defined(_WIN32)
  try {
#if defined(__cpp_char8_t)
    return fs::path(std::u8string(path.begin(), path.end()));
#else
    return fs::u8path(path);
#endif
  } catch (const fs::filesystem_error&) {
    return {};
  }
#else
  return fs::path(path);  // Native PS5/POSIX paths are byte strings.
#endif
}
}  // namespace xbox360ps5::reach_devkit
