/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <filesystem>
#include <string>

namespace platform::screenshot {

struct CaptureResult {
    bool success{false};
    std::string path;
    std::string error;
};

CaptureResult capture_active_screen();
/** Same, to an exact path (used to make the store screenshots). */
CaptureResult capture_active_screen_to(const std::filesystem::path& path);

} // namespace platform::screenshot
