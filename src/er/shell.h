// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Elden Ring FPS Unlock; see LICENSE and NOTICE.md.
#pragma once

// Elden Ring: what the host (dllmain.cpp) asks of the co-op's shell (extension.cpp) beside the FPS Unlock's extension
// interface (fps-unlock/src/dsr/extension.h).

// After attach: why the game must not run at all, because the cut-off's layer 1 or the save guard is not in (one sentence
// without its full stop); empty when both are. The launcher then ends the process (launch.h).
const char* extension_not_guarded();
