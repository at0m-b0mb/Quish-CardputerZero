/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <string>

namespace app {

/* How the camera image is turned before it is shown and read. The module can
 * sit either way up in the case, so this is a setting rather than a constant. */
enum class CameraOrientation { Normal = 0, Turned = 1, Mirrored = 2, MirroredTurned = 3 };

const char* camera_orientation_name(CameraOrientation o);

/** Theme names in QS_THEMES order, lower case, as stored in the file. */
const char* config_theme_name(int theme);

struct ApplicationConfig {
    /* index into QS_THEMES, stored by name */
    int theme = 0;
    CameraOrientation camera = CameraOrientation::Turned;
};

bool load_application_config(const std::string& path,
                             ApplicationConfig& config,
                             std::string& error);
bool save_application_config(const std::string& path,
                             const ApplicationConfig& config,
                             std::string& error);

} // namespace app
