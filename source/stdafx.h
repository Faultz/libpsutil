// libpsutil precompiled header
// Include this file first in all .cpp files
#pragma once

// ============================================================================
// C Standard Library
// ============================================================================
#include <stdio.h>
#include <cstdint>
#include <csetjmp>

// ============================================================================
// C++ Standard Library
// ============================================================================
#include <string>
#include <vector>
#include <algorithm>
#include <sstream>
#include <iostream>
#include <memory>
#include <functional>

// Threading
#include <mutex>
#include <thread>
#include <atomic>
#include <future>
#include <condition_variable>
#include <queue>

// Containers
#include <set>
#include <unordered_map>

// ============================================================================
// PlayStation SDK Headers
// ============================================================================
#include <scebase_common.h>

#include <kernel.h>
#include <libsysmodule.h>

#include <pad.h>

#include <net.h>
#include <libhttp.h>

// StubMaker's extra declarations (undocumented kernel/rtc calls) are plain C against
// standard Sce types, so they build the same on both platforms — see
// StubMaker/Include/KernelExt.h and rtcExt.h.
#include <KernelExt.h>
#include <rtcExt.h>

#if _SCE_TARGET_OS_ORBIS
#include <gnmx.h>
#elif _SCE_TARGET_OS_PROSPERO
#include <agc.h>
#endif

// ============================================================================
// Third-party Libraries
// ============================================================================
#include <fmt/core.h>
#include <fmt/format.h>
#include <fmt/os.h>

#include <minhook.h>

// ============================================================================
// Library Linkage
// ============================================================================
// Nothing is force-linked here any more. Each .cpp links the SDK stubs it calls itself
// (#pragma comment(lib) in an object is only honoured when that object is pulled into
// the link), so a PRX only records NEEDED modules for features it actually uses. The
// libraries every consumer needs (kernel, fmt, minhook, libpsutil itself) are linked
// from include/libpsutil.h.
