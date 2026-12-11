/*
 * SPDX-License-Identifier: MIT
 */
#include "camera_source.h"

#include <algorithm>
#include <chrono>
#include <cstring>

#if !USE_DESKTOP
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace platform {

namespace {

inline uint8_t clamp8(int v) {
    return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

} // namespace

CameraSource::CameraSource()
    : decoder_(qs_decoder_new()), preview_(kPreviewWidth * kPreviewHeight, 0xFF101010u) {
    status_ = decoder_ ? "Camera off" : "Out of memory";
}

CameraSource::~CameraSource() {
    stop();
    qs_decoder_free(decoder_);
}

uint32_t CameraSource::result_sequence() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return result_.sequence;
}

std::string CameraSource::status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return status_;
}

/* The frame halved and cropped to the panel. Y is averaged 2x2; U and V are
 * already at half resolution, so each viewfinder pixel has exactly one
 * chroma sample. Full-range BT.601, which is what rpicam's sYCC output is.
 * u and v may be null (a greyscale demo frame). */
void CameraSource::make_preview(const uint8_t* y, const uint8_t* u, const uint8_t* v, int w, int h,
                                std::vector<uint32_t>& out) const {
    out.resize(static_cast<size_t>(kPreviewWidth) * kPreviewHeight);
    const int top = std::max(0, (h / 2 - kPreviewHeight) / 2); /* in half-resolution rows */
    const int cw = w / 2;
    for (int py = 0; py < kPreviewHeight; py++) {
        const int hy = std::min(h / 2 - 1, top + py);
        const uint8_t* r0 = y + static_cast<size_t>(hy * 2) * w;
        const uint8_t* r1 = r0 + w;
        uint32_t* dst = out.data() + static_cast<size_t>(py) * kPreviewWidth;
        for (int px = 0; px < kPreviewWidth && px < cw; px++) {
            const int x = px * 2;
            const int luma = (r0[x] + r0[x + 1] + r1[x] + r1[x + 1] + 2) >> 2;
            if (!u || !v) {
                dst[px] = 0xFF000000u | (static_cast<uint32_t>(luma) * 0x010101u);
                continue;
            }
            const int d = u[static_cast<size_t>(hy) * cw + px] - 128;
            const int e = v[static_cast<size_t>(hy) * cw + px] - 128;
            const uint8_t r = clamp8(luma + ((359 * e) >> 8));
            const uint8_t g = clamp8(luma - ((88 * d + 183 * e) >> 8));
            const uint8_t b = clamp8(luma + ((454 * d) >> 8));
            dst[px] = 0xFF000000u | (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b;
        }
    }
}

void CameraSource::decode(const uint8_t* y, int w, int h, int stride, bool from_camera) {
    QsScan scan;
    int n;
    {
        std::lock_guard<std::mutex> dl(decode_mutex_);
        n = qs_decoder_scan(decoder_, y, w, h, stride, &scan);
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (from_camera && !active_.load()) return; /* finished after the scan screen was left */
    seen_ring_[seen_pos_] = std::max<uint8_t>(scan.seen, scan.count);
    seen_pos_ = static_cast<uint8_t>((seen_pos_ + 1) % sizeof(seen_ring_));
    if (n > 0) {
        result_.scan = scan;
        /* A second code is not always found in every frame; the most seen in
         * the last few frames is the honest count. */
        uint8_t most = 0;
        for (uint8_t s : seen_ring_) most = std::max(most, s);
        result_.codes_in_view = std::max<uint8_t>(most, scan.count);
        result_.sequence++;
    }
}

void CameraSource::submit_frame(const uint8_t* gray, int w, int h) {
    if (!decoder_ || !gray) return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::fill(std::begin(seen_ring_), std::end(seen_ring_), 0);
    }
    std::vector<uint32_t> small;
    make_preview(gray, nullptr, nullptr, w, h, small);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        preview_.swap(small);
        frame_++;
    }
    decode(gray, w, h, w, false);
}

bool CameraSource::latest_result(uint32_t last_sequence, CameraResult& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (result_.sequence == last_sequence) return false;
    out = result_;
    return true;
}

bool CameraSource::latest_preview(uint32_t last_frame, std::vector<uint32_t>& out, uint32_t& frame) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (frame_ == last_frame) return false;
    out = preview_;
    frame = frame_;
    return true;
}

#if USE_DESKTOP

bool CameraSource::start(std::string& error) {
    error = "The simulator has no camera. Press D for the demo codes.";
    std::lock_guard<std::mutex> lock(mutex_);
    status_ = "Simulated camera";
    return false;
}

void CameraSource::stop() {}

void CameraSource::reader(int) {}

void CameraSource::decoder_loop() {}

#else

namespace {

bool read_full(int fd, uint8_t* buf, size_t len, const std::atomic<bool>& stop) {
    size_t got = 0;
    while (got < len) {
        if (stop.load()) return false;
        pollfd p{fd, POLLIN, 0};
        const int r = poll(&p, 1, 200);
        if (r < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (r == 0) continue;
        const ssize_t n = read(fd, buf + got, len - got);
        if (n == 0) return false; /* the camera process went away */
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN) continue;
            return false;
        }
        got += static_cast<size_t>(n);
    }
    return true;
}

int spawn_camera(const char* exe, int orientation, int& out_fd) {
    int fds[2];
    if (pipe(fds) != 0) return -1;

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO);
    posix_spawn_file_actions_addclose(&actions, fds[0]);
    posix_spawn_file_actions_addclose(&actions, fds[1]);
    posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);

    /* rpicam-vid on this camera delivers 5/6 of the rate it is asked for
     * (measured: 30 gives 25.0 fps, 36 gives 30.0, 60 gives 49.9), so ask
     * for 36 to get kCamFps. */
    static char w[] = "640", h[] = "480", fps[] = "36";
    char* argv[20];
    int a = 0;
    argv[a++] = const_cast<char*>(exe);
    argv[a++] = const_cast<char*>("--nopreview");
    argv[a++] = const_cast<char*>("--timeout");
    argv[a++] = const_cast<char*>("0");
    argv[a++] = const_cast<char*>("--codec");
    argv[a++] = const_cast<char*>("yuv420");
    argv[a++] = const_cast<char*>("--width");
    argv[a++] = w;
    argv[a++] = const_cast<char*>("--height");
    argv[a++] = h;
    argv[a++] = const_cast<char*>("--framerate");
    argv[a++] = fps;
    /* the camera turns the picture itself, so the decoder and the
     * viewfinder see the same, upright frame */
    if (orientation == 1 || orientation == 2) argv[a++] = const_cast<char*>("--hflip");
    if (orientation == 1 || orientation == 3) argv[a++] = const_cast<char*>("--vflip");
    argv[a++] = const_cast<char*>("--output");
    argv[a++] = const_cast<char*>("-");
    argv[a] = nullptr;

    pid_t pid = -1;
    const int rc = posix_spawnp(&pid, exe, &actions, nullptr, argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    close(fds[1]);
    if (rc != 0) {
        close(fds[0]);
        return -1;
    }
    out_fd = fds[0];
    return pid;
}

} // namespace

bool CameraSource::start(std::string& error) {
    if (running_.load()) return true;
    /* A camera that died leaves finished threads behind; join them before
     * new ones are assigned, or std::thread terminates the program. */
    if (reader_.joinable() || decoder_thread_.joinable()) stop();
    if (!decoder_) {
        error = "Out of memory";
        return false;
    }
    int fd = -1;
    int pid = -1;
    for (const char* exe : {"rpicam-vid", "libcamera-vid"}) {
        pid = spawn_camera(exe, orientation_, fd);
        if (pid > 0) break;
    }
    if (pid <= 0) {
        error = "No camera tool found. Install rpicam-apps.";
        std::lock_guard<std::mutex> lock(mutex_);
        status_ = "No camera";
        return false;
    }
    child_pid_ = pid;
    child_fd_ = fd;
    stop_.store(false);
    has_frame_.store(false);
    first_frame_ms_.store(-1);
    started_ = std::chrono::steady_clock::now();
    running_.store(true);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        status_ = "Starting camera";
    }
    {
        std::lock_guard<std::mutex> lock(pending_mutex_);
        pending_ = false;
    }
    decoder_thread_ = std::thread(&CameraSource::decoder_loop, this);
    reader_ = std::thread(&CameraSource::reader, this, fd);
    return true;
}

void CameraSource::stop() {
    if (!running_.load() && !reader_.joinable() && !decoder_thread_.joinable()) return;
    stop_.store(true);
    pending_cv_.notify_all();
    if (child_pid_ > 0) kill(child_pid_, SIGTERM);
    if (reader_.joinable()) reader_.join();
    if (decoder_thread_.joinable()) decoder_thread_.join();
    if (child_pid_ > 0) {
        int st = 0;
        waitpid(child_pid_, &st, 0);
    }
    if (child_fd_ >= 0) close(child_fd_);
    child_pid_ = -1;
    child_fd_ = -1;
    running_.store(false);
    fps_.store(0.0F);
    std::lock_guard<std::mutex> lock(mutex_);
    status_ = "Camera off";
}

void CameraSource::reader(int fd) {
    const size_t ysize = static_cast<size_t>(kCamWidth) * kCamHeight;
    const size_t frame_bytes = ysize * 3 / 2;
    std::vector<uint8_t> buf(frame_bytes);
    std::vector<uint32_t> small;
    auto window_start = std::chrono::steady_clock::now();
    int frames = 0;
    while (!stop_.load()) {
        if (!read_full(fd, buf.data(), frame_bytes, stop_)) break;
        if (!has_frame_.exchange(true)) {
            first_frame_ms_.store(static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                                       std::chrono::steady_clock::now() - started_)
                                                       .count()));
            std::lock_guard<std::mutex> lock(mutex_);
            status_ = "Looking for a code";
        }
        if (!active_.load()) {
            /* another screen is up: keep the stream, skip the work */
            frames = 0;
            window_start = std::chrono::steady_clock::now();
            continue;
        }
        const uint8_t* y = buf.data();
        const uint8_t* u = y + ysize;
        const uint8_t* v = u + ysize / 4;

        make_preview(y, u, v, kCamWidth, kCamHeight, small);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            preview_.swap(small);
            frame_++;
        }
        {
            /* overwrite whatever the decoder has not picked up yet */
            std::lock_guard<std::mutex> lock(pending_mutex_);
            pending_y_.assign(y, y + ysize);
            pending_ = true;
        }
        pending_cv_.notify_one();

        frames++;
        const auto now = std::chrono::steady_clock::now();
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now - window_start).count();
        if (ms >= 1000) {
            fps_.store(static_cast<float>(frames) * 1000.0F / static_cast<float>(ms));
            frames = 0;
            window_start = now;
        }
    }
    if (!stop_.load()) {
        std::lock_guard<std::mutex> lock(mutex_);
        status_ = "Camera stopped. Is another app using it?";
    }
    running_.store(false);
    stop_.store(true);
    pending_cv_.notify_all();
}

void CameraSource::decoder_loop() {
    std::vector<uint8_t> y;
    while (true) {
        {
            std::unique_lock<std::mutex> lock(pending_mutex_);
            pending_cv_.wait(lock, [&] { return pending_ || stop_.load(); });
            if (stop_.load()) return;
            y.swap(pending_y_);
            pending_ = false;
        }
        decode(y.data(), kCamWidth, kCamHeight, kCamWidth, true);
    }
}

#endif

} // namespace platform
