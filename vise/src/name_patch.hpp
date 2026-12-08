#pragma once

#include "radio_engine.hpp"

#include <string>

namespace fm {

// Background scan for the Custom station's wheel label; renames it to new_name (empty = log only).
void name_patch_start(LogFn log, const std::string& new_name);

} // namespace fm
