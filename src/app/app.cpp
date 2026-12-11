/*
 * SPDX-FileCopyrightText: 2026 M5Stack Technology CO LTD
 *
 * SPDX-License-Identifier: MIT
 */

#include "app.h"

#include "application_config.h"
#include "asset_manager.h"
#include "camera_source.h"
#include "logger.h"
#include "linux_input.h"
#include "quish_ui.h"
#include "theme.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <thread>
#include <memory>
#include <string>

#if USE_DESKTOP
#include "desktop_simulator_frame.h"
#endif

#if !USE_DESKTOP
#if APP_USE_DRM
#include "src/drivers/display/drm/lv_linux_drm.h"
#else
#include "src/drivers/display/fb/lv_linux_fbdev.h"

#include <fcntl.h>
#include <linux/fb.h>
#include <sys/ioctl.h>
#include <unistd.h>
#endif
#endif

#ifndef APP_FRAMEBUFFER_DEVICE
#define APP_FRAMEBUFFER_DEVICE "/dev/fb0"
#endif

#ifndef APP_DRM_DEVICE
#define APP_DRM_DEVICE "/dev/dri/card0"
#endif

#ifndef APP_DRM_CONNECTOR_ID
#define APP_DRM_CONNECTOR_ID -1
#endif

#ifndef APP_CONFIG_FILE
#define APP_CONFIG_FILE "quish.conf"
#endif

namespace app {
namespace {

std::string writable_config_path() {
#if USE_DESKTOP
    return APP_CONFIG_FILE;
#else
    if (const char* xdg_config_home = std::getenv("XDG_CONFIG_HOME")) {
        const std::filesystem::path root(xdg_config_home);
        if (!root.empty() && root.is_absolute()) {
            return (root / "quish" / "quish.conf").string();
        }
    }
    if (const char* home = std::getenv("HOME")) {
        const std::filesystem::path root(home);
        if (!root.empty() && root.is_absolute()) {
            return (root / ".config" / "quish" / "quish.conf").string();
        }
    }
    return APP_CONFIG_FILE;
#endif
}

void save_config(const std::string& path, const ApplicationConfig& config) {
    std::string error;
    if (save_application_config(path, config, error)) {
        LOG_INFO("saved config: {} (theme={}, camera_orientation={})", path, config_theme_name(config.theme),
                 camera_orientation_name(config.camera));
    } else {
        LOG_WARN("failed to save config {}: {}", path, error);
    }
}

#if !USE_DESKTOP && !APP_USE_DRM
/* The panel is an SPI display behind the kernel's DRM framebuffer. Writes
 * into a mapped framebuffer are flushed to the panel only every 50 ms
 * (deferred I/O), which held the screen near 19 frames a second; a write()
 * is flushed at once. LVGL's own write() path sends one row per call, which
 * can split a frame into several transfers, so this sends a full-width area
 * in a single write. Measured on the device: about twice the panel rate. */
int g_fb_fd = -1;
uint32_t g_fb_line = 0;

void fb_flush(lv_display_t* disp, const lv_area_t* area, uint8_t* px) {
    const int32_t w = lv_area_get_width(area);
    const int32_t h = lv_area_get_height(area);
    const uint32_t stride = lv_draw_buf_width_to_stride(w, LV_COLOR_FORMAT_RGB565);
    const off_t pos = static_cast<off_t>(area->y1) * g_fb_line + static_cast<off_t>(area->x1) * 2;
    if (area->x1 == 0 && stride == g_fb_line) {
        (void)!pwrite(g_fb_fd, px, static_cast<size_t>(stride) * h, pos);
    } else {
        for (int32_t r = 0; r < h; r++) {
            (void)!pwrite(g_fb_fd, px + static_cast<size_t>(r) * stride, static_cast<size_t>(w) * 2,
                          pos + static_cast<off_t>(r) * g_fb_line);
        }
    }
    lv_display_flush_ready(disp);
}

void use_direct_flush(lv_display_t* display) {
    const int fd = open(APP_FRAMEBUFFER_DEVICE, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return;
    fb_fix_screeninfo fi{};
    fb_var_screeninfo vi{};
    if (ioctl(fd, FBIOGET_FSCREENINFO, &fi) != 0 || ioctl(fd, FBIOGET_VSCREENINFO, &vi) != 0 ||
        vi.bits_per_pixel != 16 || vi.xoffset != 0 || vi.yoffset != 0 ||
        static_cast<int32_t>(vi.xres) != lv_display_get_horizontal_resolution(display) ||
        lv_display_get_rotation(display) != LV_DISPLAY_ROTATION_0) {
        close(fd);
        LOG_INFO("display: keeping LVGL's framebuffer flush");
        return;
    }
    g_fb_fd = fd;
    g_fb_line = fi.line_length;
    lv_display_set_flush_cb(display, fb_flush);
    LOG_INFO("display: direct framebuffer writes, line {} bytes", g_fb_line);
}
#endif

#if !USE_DESKTOP
lv_display_t* init_device_display() {
#if APP_USE_DRM
    auto* display = lv_linux_drm_create();
    if (!display) {
        return nullptr;
    }

    if (lv_linux_drm_set_file(display, APP_DRM_DEVICE, APP_DRM_CONNECTOR_ID) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }

    platform::init_key_input(display);
    return display;
#else
    auto* display = lv_linux_fbdev_create();
    if (!display) {
        return nullptr;
    }

    if (lv_linux_fbdev_set_file(display, APP_FRAMEBUFFER_DEVICE) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }
    use_direct_flush(display);

    platform::init_key_input(display);
    return display;
#endif
}
#endif

} // namespace

int Application::run() {
    /* stdout goes to the journal through a pipe, which buffers it fully:
     * every line was stamped when the app quit. One line at a time instead. */
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    logger::Logger::init();
    logger::Logger::set_tag("quish");

    lv_init();

    AssetManager assets;
    for (const auto& root : assets.roots()) {
        LOG_INFO("asset root: {}", root.string());
    }

    const std::string user_config_path = writable_config_path();
    std::string loaded_config_path = APP_CONFIG_FILE;
    if (user_config_path != APP_CONFIG_FILE) {
        std::error_code filesystem_error;
        if (std::filesystem::is_regular_file(user_config_path, filesystem_error)) {
            loaded_config_path = user_config_path;
        }
    }

    ApplicationConfig config;
    std::string config_error;
    if (!load_application_config(loaded_config_path, config, config_error)) {
        LOG_WARN("failed to load config {}: {}; using defaults", loaded_config_path, config_error);
        config.theme = 0;
    }

    /* The camera takes about 1.7 s to give its first frame; start it now so
     * that time overlaps the rest of start-up. */
    platform::CameraSource camera;
    camera.set_orientation(static_cast<int>(config.camera));
    {
        std::string camera_error;
        if (!camera.start(camera_error)) LOG_INFO("camera: {}", camera_error);
    }

#if USE_DESKTOP
    DesktopSimulatorFrame simulator_frame(assets);
    auto* display = simulator_frame.display();
#else
    auto* display = init_device_display();
#endif
    if (!display) {
        LOG_ERROR("failed to initialize display");
        return 1;
    }

    view::apply_lvgl_theme(display, config.theme, LV_FONT_DEFAULT);

    view::QuishUi ui(assets, camera, config.theme, static_cast<int>(config.camera));
    ui.start();

    /* QUISH_SHOTS=<dir> walks the screens and writes the store screenshots. */
    if (const char* shots = std::getenv("QUISH_SHOTS"); shots && shots[0] != '\0') {
        ui.run_shot_script(shots);
    }

    int last_theme = config.theme;
    int last_orientation = static_cast<int>(config.camera);
    LOG_INFO("Quish started at {}x{}", lv_display_get_horizontal_resolution(display),
             lv_display_get_vertical_resolution(display));
    while (!ui.quit_requested()
#if USE_DESKTOP
           && simulator_frame.process_events()
#endif
    ) {
        /* Sleep until LVGL's next timer is due. lv_delay_ms() spins when no
         * delay callback is set, which held a whole core at 100%. */
        uint32_t idle = lv_timer_handler();
        const bool theme_changed = ui.theme() != last_theme;
        if (theme_changed) {
            last_theme = ui.theme();
            view::apply_lvgl_theme(display, last_theme, LV_FONT_DEFAULT);
        }
        if (theme_changed || ui.camera_orientation() != last_orientation) {
            last_orientation = ui.camera_orientation();
            config.theme = last_theme;
            config.camera = static_cast<CameraOrientation>(last_orientation);
            if (!std::getenv("QUISH_SHOTS")) save_config(user_config_path, config);
        }
        if (idle == LV_NO_TIMER_READY || idle > 10) idle = 10;
        std::this_thread::sleep_for(std::chrono::milliseconds(idle < 1 ? 1 : idle));
    }
    camera.stop();
    return 0;
}

} // namespace app
