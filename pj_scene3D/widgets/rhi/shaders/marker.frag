// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
#version 440

#extension GL_GOOGLE_include_directive : require
#include "srgb.glslinc"

layout(std140, binding = 8) uniform RenderMode {
    ivec4 render_mode;  // x: linear HDR target, z: preserve marker colours
};

layout(location = 0) in vec4 marker_color;
layout(location = 0) out vec4 fragment_color;

void main() {
    vec3 color = render_mode.x != 0 && render_mode.z != 0 ? srgbToLinear(marker_color.rgb) : marker_color.rgb;
    fragment_color = vec4(color, marker_color.a);
}
