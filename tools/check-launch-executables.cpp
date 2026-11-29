// SPDX-License-Identifier: MIT
#include "xbox360ps5/launch_executables.hpp"
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
using xbox360ps5::launch_executables::Select;

int main() {
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto root = fs::temp_directory_path() / ("ps5x360-launch-test-" + std::to_string(stamp));
  fs::create_directory(root);
  struct Cleanup { fs::path path; ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); } } cleanup{root};
  auto write = [&](const char* name, const char* contents = "test") {
    std::ofstream out(root / name, std::ios::binary | std::ios::trunc);
    out << contents;
    if (!out) throw std::runtime_error("fixture write");
  };
  auto actual = [&]() {
    std::vector<fs::directory_entry> entries;
    for (const auto& entry : fs::directory_iterator(root)) entries.push_back(entry);
    std::vector<std::string> names;
    for (const auto& p : Select(root, entries)) names.push_back(p.filename().string());
    return names;
  };
  int checks = 0;
  auto check = [&](std::initializer_list<std::string> expected, const char* what) {
    if (actual() != std::vector<std::string>(expected)) throw std::runtime_error(what);
    ++checks;
  };
  check({}, "empty folder");
  write("halo3_cache_debug.xex");
  check({"halo3_cache_debug.xex"}, "single nondefault XEX");
  write("halo3_cache_play.xex");
  check({}, "ambiguous unlisted XEX files");
  write("default.xex");
  check({"default.xex"}, "default wins without manifest");
  write("imported_module.xex");
  fs::create_directory(root / "folder.xex");
  check({"default.xex"}, "no automatic module or directory entry");
  write("ps5x360-executables.txt",
        "# Explicit launchables\r\n"
        "  halo3_cache_debug.xex  \r\n"
        "halo3_cache_play.xex\n"
        "default.xex\n"
        "halo3_cache_debug.xex\n"
        "../imported_module.xex\n"
        "sub\\imported_module.xex\n"
        "C:imported_module.xex\n"
        "folder.xex\n"
        "missing.xex\n");
  check({"halo3_cache_debug.xex", "halo3_cache_play.xex", "default.xex"},
        "manifest order, trimming, duplicates, missing and invalid paths");
  write("ps5x360-executables.txt", "missing.xex\n# comment\n");
  check({"default.xex"}, "invalid manifest retains legacy behavior");
  write("ps5x360-executables.txt", "halo3_cache_play.xex\n");
  check({"halo3_cache_play.xex"}, "explicit selection without default");
  write("ps5x360-executables.txt", "halo3_cache_debug.xex\n");
  check({"halo3_cache_debug.xex"}, "manifest change replaces selection");
  fs::remove(root / "ps5x360-executables.txt");
  fs::remove(root / "default.xex");
  fs::remove(root / "imported_module.xex");
  fs::remove(root / "halo3_cache_play.xex");
  fs::remove(root / "halo3_cache_debug.xex");
  write("DEFAULT.XEX");
  check({"DEFAULT.XEX"}, "uppercase extension and default");
  std::cout << "PASS " << checks << "/" << checks << " launcher selection checks\n";
}
