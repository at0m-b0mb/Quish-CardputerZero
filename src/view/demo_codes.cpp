/*
 * SPDX-License-Identifier: MIT
 */
#include "demo_codes.h"

#include "qrcodegen.h"

#include <algorithm>

namespace view {

namespace {

const DemoCode kDemos[] = {
    {"cafe menu", "https://order.lindencafe.example/table/7", nullptr},
    {"parking meter", "https://citypark-pay.icu/verify?zone=4412", nullptr},
    {"sticker over a meter", "https://parking.westford.example/pay?zone=4412",
     "https://westford-parking.top/pay?zone=4412"},
    {"parcel card", "https://evri.parcel-redelivery.top/fee", nullptr},
    {"dynamic QR poster", "https://qrco.de/bfK2xA", nullptr},
    {"cafe Wi-Fi", "WIFI:T:WPA;S:Linden Cafe;P:flatwhite24;;", nullptr},
    {"airport Wi-Fi", "WIFI:T:nopass;S:Free_Airport_WiFi;;", nullptr},
    {"UPI at a till", "upi://pay?pa=lindencafe@okaxis&pn=Linden%20Cafe&am=240.00", nullptr},
    {"UPI parking sign", "upi://pay?pa=rk.parking77@ybl&pn=HDFC%20Bank%20Parking&am=500", nullptr},
    {"crypto donation", "bitcoin:bc1qar0srrr7xfkvy5l643lydnw9re59gtzzwf5mdq?amount=0.05&label=Donate", nullptr},
};

/* A deterministic grain so a demo frame looks like a camera frame, not a
 * vector drawing, without making the screenshots differ between runs. */
uint8_t grain(uint32_t i) {
    i ^= i >> 13;
    i *= 0x5bd1e995u;
    i ^= i >> 15;
    return static_cast<uint8_t>(i & 15);
}

bool draw(const char* text, std::vector<uint8_t>& gray, int w, int h, int cx, int cy, int max_px) {
    uint8_t qr[qrcodegen_BUFFER_LEN_MAX];
    uint8_t tmp[qrcodegen_BUFFER_LEN_MAX];
    if (!qrcodegen_encodeText(text, tmp, qr, qrcodegen_Ecc_MEDIUM, qrcodegen_VERSION_MIN,
                              qrcodegen_VERSION_MAX, qrcodegen_Mask_AUTO, true)) {
        return false;
    }
    const int size = qrcodegen_getSize(qr);
    const int scale = std::max(2, max_px / (size + 8));
    const int quiet = 4 * scale;
    const int total = size * scale + 2 * quiet;
    const int ox = cx - total / 2;
    const int oy = cy - total / 2;
    for (int y = 0; y < total; y++) {
        for (int x = 0; x < total; x++) {
            const int px = ox + x;
            const int py = oy + y;
            if (px < 0 || py < 0 || px >= w || py >= h) continue;
            const int mx = (x - quiet) / scale;
            const int my = (y - quiet) / scale;
            const bool inside = x >= quiet && y >= quiet && mx < size && my < size;
            const bool dark = inside && qrcodegen_getModule(qr, mx, my);
            gray[static_cast<size_t>(py) * w + px] = dark ? 32 : 232;
        }
    }
    return true;
}

} // namespace

size_t demo_count() {
    return sizeof(kDemos) / sizeof(kDemos[0]);
}

const DemoCode& demo_at(size_t index) {
    return kDemos[index % demo_count()];
}

bool demo_render(const DemoCode& demo, std::vector<uint8_t>& gray, int w, int h) {
    gray.assign(static_cast<size_t>(w) * h, 0);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            /* a dim table top, lighter towards the middle */
            const int dx = x - w / 2;
            const int dy = y - h / 2;
            const int vignette = (dx * dx + dy * dy) / 2600;
            const int v = 150 - vignette + grain(static_cast<uint32_t>(y * w + x));
            gray[static_cast<size_t>(y) * w + x] = static_cast<uint8_t>(std::clamp(v, 40, 255));
        }
    }
    if (demo.second) {
        return draw(demo.payload, gray, w, h, w / 4 + 10, h / 2, w / 2 - 30) &&
               draw(demo.second, gray, w, h, 3 * w / 4 - 10, h / 2, w / 2 - 30);
    }
    return draw(demo.payload, gray, w, h, w / 2, h / 2, h - 60);
}

} // namespace view
