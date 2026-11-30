#pragma once

#include <switch.h>

Result armTitleOverride(u64 programId);
Result clearTitleOverride(u64* pendingTitle = nullptr);
