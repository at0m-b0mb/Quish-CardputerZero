/*
 * The demo set: real codes, drawn into a camera-sized frame and read back
 * through the same decoder the camera uses -- so a demo exercises the whole
 * path, not a shortcut around it. Every domain is fictional or reserved;
 * the scams imitate real brands only so that the detection has something to
 * detect, and nothing is ever opened.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace view {

struct DemoCode {
    const char* name; /* shown in the lead line: "Demo: parking meter" */
    const char* payload;
    const char* second; /* a second code in the same frame, or nullptr */
};

size_t demo_count();
const DemoCode& demo_at(size_t index);

/** Render the demo's code(s) into a greyscale frame of w x h. */
bool demo_render(const DemoCode& demo, std::vector<uint8_t>& gray, int w, int h);

} // namespace view
