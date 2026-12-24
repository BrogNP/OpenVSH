#pragma once

namespace custom_render {

// The firmware's easing curve, 3t^2 - 2t^3, held to 0 and 1 outside the range.
// 0x3E980 and 0x453AC.
template <typename T>
constexpr T Smoothstep(T from, T to, T x) {
    if (x < from) return T(0);
    if (x >= to) return T(1);
    const T t = (x - from) / (to - from);
    return t * t * (T(3) - T(2) * t);
}

}  // namespace custom_render
