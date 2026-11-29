// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace xbox360ps5 {
namespace launch_executables {
namespace fs = std::filesystem;
inline std::string LowerAscii(std::string s) {
  for (char& c : s) if (c >= 'A' && c <= 'Z') c = char(c + ('a' - 'A'));
  return s;
}

// Only explicitly named local XEX files are exposed in a multi-build folder.
// Other XEX modules are not exposed automatically; list only launchable executables.
inline std::vector<fs::path> Select(const fs::path& directory,
                                    const std::vector<fs::directory_entry>& entries) {
  std::vector<fs::path> candidates, selected;
  for (const auto& entry : entries) {
    std::error_code ec;
    if (entry.is_regular_file(ec) && LowerAscii(entry.path().extension().string()) == ".xex")
      candidates.push_back(entry.path());
  }
  std::sort(candidates.begin(), candidates.end());
  std::ifstream manifest(directory / "ps5x360-executables.txt");
  for (std::string line; std::getline(manifest, line);) {
    const auto first = line.find_first_not_of(" \t\r");
    if (first == std::string::npos || line[first] == '#') continue;
    line = line.substr(first, line.find_last_not_of(" \t\r") - first + 1);
    if (line.find_first_of("/\\:") != std::string::npos) continue;
    for (const auto& candidate : candidates) {
      if (candidate.filename().string() == line &&
          std::find(selected.begin(), selected.end(), candidate) == selected.end())
        selected.push_back(candidate);
    }
  }
  if (!selected.empty()) return selected;
  // Preserve the existing default.xex / single executable behavior.
  for (const auto& candidate : candidates)
    if (LowerAscii(candidate.filename().string()) == "default.xex") return {candidate};
  if (candidates.size() == 1) return candidates;
  return {};
}
}  // namespace launch_executables
}  // namespace xbox360ps5
