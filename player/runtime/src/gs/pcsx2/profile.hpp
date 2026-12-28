#pragma once

#include "Config.h"
#include <string_view>

namespace cttr::machine::gs::pcsx2 {
void apply_profile(Pcsx2Config::GSOptions& gs, int blending, std::string_view overrides);
}
