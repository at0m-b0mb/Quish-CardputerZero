/*
 * The camera, as Quish needs it: frames in, a colour viewfinder and decoded
 * codes out.
 *
 * On the device this runs `rpicam-vid --codec yuv420` as a child process.
 * Two threads share the work so the viewfinder never waits for the decoder:
 *
 *   reader  -- reads every frame from the pipe, turns it into the colour
 *              viewfinder image, and leaves the newest Y plane for...
 *   decoder -- which reads codes from whatever frame is newest when it is
 *              free. Frames that arrive while it is busy are skipped, not
 *              queued, so a slow decode never makes the picture lag.
 *
 * The Y plane of YUV420 *is* a greyscale image, so quirc reads it directly.
 *
 * 640x480 is chosen because both planes are then a multiple of 64 bytes wide,
 * so rpicam's stride padding is zero and the bytes on the pipe are exactly
 * w*h*3/2 per frame (checked on hardware 2026-12-10). Change the size and
 * that assumption has to be rechecked.
 *
 * In the desktop simulator there is no camera. start() reports that, and the
 * demo codes feed the same decoder through submit_frame() instead.
 *
 * Nothing here talks to the network or writes anything to disk.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include "qs_decode.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace platform {

constexpr int kCamWidth = 640;
constexpr int kCamHeight = 480;
constexpr int kCamFps = 30;
/* The viewfinder fills the panel: the frame halved to 320x240, then the
 * middle 170 rows, so the code in the middle of the screen is the code in
 * the middle of the frame. */
constexpr int kPreviewWidth = 320;
constexpr int kPreviewHeight = 170;

/* Matches app::CameraOrientation: 0 normal, 1 turned 180, 2 mirrored,
 * 3 mirrored and turned. */
constexpr int kOrientationCount = 4;

struct CameraResult {
    QsScan scan{};
    uint8_t codes_in_view{0}; /* most codes seen in any of the last few frames */
    uint32_t sequence{0};
};

class CameraSource {
public:
    CameraSource();
    ~CameraSource();
    CameraSource(const CameraSource&) = delete;
    CameraSource& operator=(const CameraSource&) = delete;

    /** Start the live camera. False with a reason when there is none. */
    bool start(std::string& error);
    void stop();
    bool running() const { return running_.load(); }
    /** Running, but no frame has arrived yet (the camera takes ~1.7 s). */
    bool warming() const { return running_.load() && !has_frame_.load(); }
    /** Milliseconds from start() to the first frame, or -1 before it. */
    int first_frame_ms() const { return first_frame_ms_.load(); }

    /** While inactive the camera keeps streaming but its frames are dropped
     *  unread: no viewfinder, no decoding. Coming back is then instant
     *  instead of a fresh 1.7 s start. */
    void set_active(bool on) { active_.store(on); }
    bool active() const { return active_.load(); }

    /** The sequence number of the newest decode, to skip one already seen. */
    uint32_t result_sequence() const;

    /** Orientation applied by the camera from the next start(). */
    void set_orientation(int o) { orientation_ = ((o % kOrientationCount) + kOrientationCount) % kOrientationCount; }
    int orientation() const { return orientation_; }

    /** Feed one greyscale frame from somewhere other than the camera (the
     *  demo set). Decodes synchronously on the caller's thread. */
    void submit_frame(const uint8_t* gray, int w, int h);

    /** The latest decode, if it is newer than `last_sequence`. */
    bool latest_result(uint32_t last_sequence, CameraResult& out);

    /** Copy the newest viewfinder image (kPreviewWidth x kPreviewHeight,
     *  XRGB8888). False if there is no frame newer than `last_frame`. */
    bool latest_preview(uint32_t last_frame, std::vector<uint32_t>& out, uint32_t& frame);

    float fps() const { return fps_.load(); } /* frames shown per second */
    std::string status() const;

private:
    void reader(int fd);
    void decoder_loop();
    void decode(const uint8_t* y, int w, int h, int stride, bool from_camera);
    void make_preview(const uint8_t* y, const uint8_t* u, const uint8_t* v, int w, int h,
                      std::vector<uint32_t>& out) const;

    QsDecoder* decoder_{nullptr};
    std::mutex decode_mutex_; /* the decoder is used by one thread at a time */
    std::thread reader_;
    std::thread decoder_thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> stop_{false};
    std::atomic<bool> active_{true};
    std::atomic<bool> has_frame_{false};
    std::atomic<int> first_frame_ms_{-1};
    std::chrono::steady_clock::time_point started_{};
    std::atomic<float> fps_{0.0F};
    int child_pid_{-1};
    int child_fd_{-1};
    int orientation_{1};

    /* reader -> decoder hand-off: the newest Y plane only */
    std::mutex pending_mutex_;
    std::condition_variable pending_cv_;
    std::vector<uint8_t> pending_y_;
    bool pending_{false};

    mutable std::mutex mutex_; /* guards everything below */
    CameraResult result_{};
    std::vector<uint32_t> preview_;
    uint32_t frame_{0};
    uint8_t seen_ring_[6]{};
    uint8_t seen_pos_{0};
    std::string status_;
};

} // namespace platform
