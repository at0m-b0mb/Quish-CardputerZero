/*
 * quish-probe: the device's online check, from a computer.
 *
 *   quish-probe [--resolve host:port:addr]... <url> [<url> ...]
 *
 * Grades each link the way Quish does offline, then follows it exactly as
 * the device's online check does (same code: src/platform/link_probe.cpp)
 * and prints the route, every finding, and the online grade. Use it to test
 * links in bulk, and to check the online rules against pages you control.
 * It opens every link it is given: run it only on links you are allowed to
 * open, ideally from a machine and network you do not mind being seen.
 *
 * SPDX-License-Identifier: MIT
 */
#include "link_probe.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <url> [<url> ...]\n", argv[0]);
        return 2;
    }
    int worst = 0;
    for (int i = 1; i < argc; i++) {
        if (std::strcmp(argv[i], "--resolve") == 0 && i + 1 < argc) {
            platform::LinkProbe::test_resolve(argv[++i]);
            continue;
        }
        const char* url = argv[i];
        QsPayload p;
        qs_payload_parse(reinterpret_cast<const uint8_t*>(url), std::strlen(url), &p);
        QsResult off;
        qs_grade(&p, 1, &off);
        std::printf("%s\n  offline  %s %u  %s\n", url, gk_grade_name(off.v.grade), off.v.score, off.verdict_word);

        platform::LinkProbe probe;
        probe.start(p.has_url ? p.url : url);
        QsWebFacts f;
        while (!probe.take(f)) std::this_thread::sleep_for(std::chrono::milliseconds(50));

        QsWebResult r;
        qs_web_grade(&off, &f, &r);
        for (uint8_t h = 0; h < f.hop_count; h++) {
            std::printf("  %s %3d  %s\n", h == 0 ? "route" : "     ", f.hop[h].status, f.hop[h].url);
        }
        for (uint8_t k = 0; k < r.find_count; k++) {
            char pts[8];
            if (r.find[k].points) std::snprintf(pts, sizeof(pts), "-%u", r.find[k].points);
            else std::snprintf(pts, sizeof(pts), "note");
            std::printf("  %5s  %s: %s\n", pts, r.find[k].label, r.find[k].detail);
        }
        std::printf("  online   %s %u  %s  (%s)\n\n", gk_grade_name(r.grade), r.score, r.word,
                    r.reached ? "page read" : "page not read");
        if (r.grade > worst) worst = r.grade;
    }
    return worst >= GkGradeD ? 1 : 0;
}
