// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "media.h"
#include <filesystem>

namespace standalone {
Media ReadMedia(Model model, const std::filesystem::path& path);
Bytes ReadFile(const std::filesystem::path& path);
}
