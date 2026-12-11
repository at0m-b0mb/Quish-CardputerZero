/*
 * The online check: follow a link the way a phone would, on a thread of its
 * own, and gather what qs_web_grade() needs.
 *
 * Runs only when the user asks, from the confirmation screen. It sends no
 * cookies, runs no scripts and submits nothing; it reads at most the first
 * 256 KB of each page. It looks the final domain up at rdap.org. Everything
 * it learns is in QsWebFacts; nothing is stored or sent anywhere else.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include "qs_web.h"

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

namespace platform {

class LinkProbe {
public:
    LinkProbe() = default;
    ~LinkProbe();
    LinkProbe(const LinkProbe&) = delete;
    LinkProbe& operator=(const LinkProbe&) = delete;

    /** Start checking `url`. Cancels a check already running. */
    void start(const std::string& url);
    /** Stop a running check; its result is dropped. */
    void cancel();
    bool busy() const { return busy_.load(); }
    /** The finished facts, once: true the first time after a check ends. */
    bool take(QsWebFacts& out);
    /** What it is doing now, for the screen. */
    std::string stage() const;
    /** Testing only: answer for a host:port from a fixed address (curl's
     *  CURLOPT_RESOLVE, "host:port:addr"). Used by quish-probe. */
    static void test_resolve(const std::string& entry);

private:
    void run(std::string url, unsigned gen);
    void set_stage(const char* s);

    std::thread worker_;
    std::atomic<bool> busy_{false};
    std::atomic<bool> cancel_{false};
    /* bumped by every start and cancel: a run publishes only if it is still current */
    std::atomic<unsigned> gen_{0};
    mutable std::mutex mutex_;
    QsWebFacts facts_{};
    bool ready_{false};
    std::string stage_;
};

} // namespace platform
