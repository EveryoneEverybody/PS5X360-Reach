// SPDX-License-Identifier: MIT
#include "xbox360ps5/application_identity.hpp"
#include "xbox360ps5/i18n.hpp"
#include <cassert>
#include <iostream>
#include <string_view>

using namespace std::literals;
int main() {
#ifdef XBOX360PS5_REACH_TEST_TITLE
  static_assert(XBOX360PS5_TITLE_ID == "PPSA50012"sv);
  static_assert(XBOX360PS5_INSTALL_ROOT == "/data/homebrew/PPSA50012"sv);
  static_assert(XBOX360PS5_STORAGE_ROOT == "/download0/xbox360ps5-reach"sv);
  static_assert(XBOX360PS5_NET_LOG_PORT == 9101);
  static_assert(XBOX360PS5_WEB_PORT_BASE == 8368);
#else
  static_assert(XBOX360PS5_TITLE_ID == "PPSA50011"sv);
  static_assert(XBOX360PS5_INSTALL_ROOT == "/data/homebrew/PPSA50011"sv);
  static_assert(XBOX360PS5_STORAGE_ROOT == "/download0/xbox360ps5"sv);
  static_assert(XBOX360PS5_NET_LOG_PORT == 9100);
  static_assert(XBOX360PS5_WEB_PORT_BASE == 8360);
#endif
  xbox360ps5::ui_language = 1;
  assert(std::string_view(xbox360ps5::Tr("Arquivos .patch.toml (formato do Xenia Canary) ficam em " XBOX360PS5_INSTALL_ROOT "/assets/patches/.")) ==
      "Place .patch.toml files (Xenia Canary format) in " XBOX360PS5_INSTALL_ROOT "/assets/patches/."sv);
  assert(std::string_view(xbox360ps5::Tr("Remover um local não apaga os jogos. Logs: " XBOX360PS5_STORAGE_ROOT "/LOGS")) ==
      "Removing a location does not delete games. Logs: " XBOX360PS5_STORAGE_ROOT "/LOGS"sv);
  std::cout << "Application identity and translated paths PASS: " << XBOX360PS5_TITLE_ID << '\n';
}
