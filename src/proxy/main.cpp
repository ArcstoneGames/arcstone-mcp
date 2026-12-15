// Copyright 2026 Arcstone Games
// SPDX-License-Identifier: Apache-2.0
// The program that arcstone_mcp_add_proxy adds:
//
//   <proxy> <server program> [<argument>...]
#include "proxy.h"

int wmain(int argument_count, wchar_t** arguments) {
    return arcstone::mcp::proxy::run({arguments + (argument_count > 0 ? 1 : 0), arguments + argument_count});
}
