/* SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-VieLotus-Commercial */
/* Copyright (c) 2026 Trần Phát Đạt (Steve Dat) */
#pragma once

namespace win_rtl {

struct RectFMetrics {
    float x;
    float y;
    float w;
    float h;
};

inline constexpr RectFMetrics MirrorRect(
    float x,
    float y,
    float w,
    float h,
    float canvasW,
    bool isRtl
) {
    if (!isRtl) {
        return { x, y, w, h };
    }
    return { canvasW - (x + w), y, w, h };
}

inline constexpr float MirrorX(float x, float canvasW, bool isRtl) {
    return isRtl ? (canvasW - x) : x;
}

inline constexpr bool ShouldMirrorChildTextControl(
    bool isRtl,
    bool forceLtrTypingControl
) {
    return isRtl && !forceLtrTypingControl;
}

} // namespace win_rtl
