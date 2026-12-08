#pragma once

#include "radio_engine.hpp"

#include <string>

namespace fm {

// Background scan: replaces the borrowed wheel name old_name with new_name in game memory.
void name_patch_start(LogFn log, const std::string& old_name, const std::string& new_name);

} // namespace fm
