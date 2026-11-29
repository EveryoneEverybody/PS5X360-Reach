// SPDX-License-Identifier: MIT
#include "xbox360ps5/reach_devkit.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
using namespace xbox360ps5::reach_devkit;
void Put32(std::vector<uint8_t>& data, size_t at, uint32_t v) {
  for (size_t i = 0; i < 4; ++i) data[at + i] = uint8_t(v >> (24 - 8 * i));
}
void Put16(std::vector<uint8_t>& data, size_t at, uint16_t v) {
  data[at] = uint8_t(v >> 8); data[at + 1] = uint8_t(v);
}
std::vector<uint8_t> Fixture(uint32_t title, bool import_xbdm) {
  std::vector<uint8_t> data(256, 0);
  Put32(data, 0, 0x58455832); Put32(data, 8, 256); Put32(data, 20, 2);
  Put32(data, 24, 0x40006); Put32(data, 28, 40);
  Put32(data, 32, 0x103FF); Put32(data, 36, 64); Put32(data, 52, title);
  // Strings have aligned offsets; record names select actual imports.
  Put32(data, 64, 12 + 20 + 44); Put32(data, 68, 20); Put32(data, 72, 2);
  const std::string first = "xam.xex", second = "XBDM.XEX";
  std::copy(first.begin(), first.end(), data.begin() + 76);
  std::copy(second.begin(), second.end(), data.begin() + 84);
  Put32(data, 96, 44);
  Put16(data, 132, import_xbdm ? 1 : 0); Put16(data, 134, 1);
  return data;
}
int main(int argc, char** argv) {
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto root = fs::temp_directory_path() / ("ps5x360-devkit-" + std::to_string(stamp));
  fs::create_directory(root);
  struct Cleanup { fs::path p; ~Cleanup() { std::error_code ec; fs::remove_all(p, ec); } } cleanup{root};
  int checks = 0;
  auto require = [&](bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
    ++checks;
  };
  const auto xex = root / "test.xex";
  auto write = [](const fs::path& p, const std::vector<uint8_t>& data) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!f) throw std::runtime_error("fixture write");
  };
  auto check = [&](std::vector<uint8_t> data, Profile want, const char* why) {
    write(xex, data); require(Inspect(xex) == want, why);
  };
  check(Fixture(0x4D53085B, true), Profile::development, "Reach XBDM import");
  check(Fixture(0x4D53085B, false), Profile::retail, "unused XBDM string");
  check(Fixture(0x12345678, true), Profile::unknown, "unrelated title");
  auto bad = Fixture(0x4D53085B, true); Put16(bad, 134, 0);
  check(bad, Profile::retail, "zero XBDM records");
  bad = Fixture(0x4D53085B, true); Put32(bad, 96, 0);
  check(bad, Profile::unknown, "invalid record size");
  bad = Fixture(0x4D53085B, true); Put16(bad, 132, 2);
  check(bad, Profile::unknown, "invalid name index");
  bad = Fixture(0x4D53085B, true); Put32(bad, 8, 0xffffffffu);
  check(bad, Profile::unknown, "oversized header");
  bad = Fixture(0x4D53085B, true); bad.resize(100);
  check(bad, Profile::unknown, "truncated header");
  bad = Fixture(0x4D53085B, true); Put32(bad, 36, 250);
  check(bad, Profile::unknown, "truncated import pointer");
  bad = Fixture(0x4D53085B, true); Put32(bad, 68, 0xffffffffu);
  check(bad, Profile::unknown, "oversized string table");
  const auto pending = root / "launch_data.bin";
  require(PeekLoaderHostPath(pending).empty(), "missing loader data");
  write(pending, {3, 0, 'a', 'b', 'c'});
  require(PeekLoaderHostPath(pending) == fs::path("abc"), "pending host path");
  require(fs::file_size(pending) == 5, "peek does not consume loader file");
  write(pending, {4, 0, 'a', 'b'});
  require(PeekLoaderHostPath(pending).empty(), "truncated pending path");
  write(pending, {3, 0, 'a', 0, 'c'});
  require(PeekLoaderHostPath(pending).empty(), "embedded NUL rejected");
  std::cout << "PASS " << checks << "/" << checks << " synthetic checks\n";
  // Optional pairs of expected mode and authorized local executable path.
  if ((argc - 1) % 2) return 2;
  for (int i = 1; i < argc; i += 2) {
    const auto want = std::string(argv[i]) == "dev" ? Profile::development : Profile::retail;
    const auto actual = Inspect(fs::path(argv[i + 1]));
    if (actual != want) { std::cerr << "FAIL " << argv[i + 1] << "\n"; return 1; }
    std::cout << "PASS " << fs::path(argv[i + 1]).filename().string() << "\n";
  }
}
