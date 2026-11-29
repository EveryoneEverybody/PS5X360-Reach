// SPDX-License-Identifier: MIT
#pragma once

// The separate Reach title deliberately uses its own install and storage roots.
// Without this build option, preserve the upstream title's exact defaults.
#if defined(XBOX360PS5_REACH_TEST_TITLE)
#define XBOX360PS5_TITLE_ID "PPSA50012"
#define XBOX360PS5_STORAGE_ROOT "/download0/xbox360ps5-reach"
#define XBOX360PS5_NET_LOG_PORT 9101
#define XBOX360PS5_NET_LOG_PORT_TEXT "9101"
#define XBOX360PS5_WEB_PORT_BASE 8368
#else
#define XBOX360PS5_TITLE_ID "PPSA50011"
#define XBOX360PS5_STORAGE_ROOT "/download0/xbox360ps5"
#define XBOX360PS5_NET_LOG_PORT 9100
#define XBOX360PS5_NET_LOG_PORT_TEXT "9100"
#define XBOX360PS5_WEB_PORT_BASE 8360
#endif
#define XBOX360PS5_INSTALL_ROOT "/data/homebrew/" XBOX360PS5_TITLE_ID
