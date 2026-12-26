// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 zofrea1. Prepare to Co-op Edition; see LICENSE and NOTICE.md.
//
// Elden Ring's overlay (src/er/overlay.cpp): a picture drawn over the finished frame, pixel for pixel, with Direct3D 12.
// The quad comes from the vertex number (a strip of four, no vertex buffer). The root signature is part of the vertex
// shader, so nothing has to be asked of d3d12.dll. Compiled by tools/make_er_shaders.bat into overlay12_vs.h / _ps.h.
//
// g_mode.x 0: the back buffer is an ordinary one (sRGB values, as the picture's). 1: the game shows HDR, so the back buffer
// holds PQ (SMPTE ST 2084) values with BT.2020 primaries: the picture is converted, its white at g_mode.y nits.
#define ROOT                                                                                                                 \
    "RootFlags(0), RootConstants(num32BitConstants = 8, b0), DescriptorTable(SRV(t0, flags = DATA_VOLATILE), visibility = SHADER_VISIBILITY_PIXEL)," \
    "StaticSampler(s0, filter = FILTER_MIN_MAG_MIP_POINT, addressU = TEXTURE_ADDRESS_CLAMP,"                                 \
    "addressV = TEXTURE_ADDRESS_CLAMP, addressW = TEXTURE_ADDRESS_CLAMP, visibility = SHADER_VISIBILITY_PIXEL)"

cbuffer Constants : register(b0) {
    float4 g_rect;  // the corners in clip space (x0, y0, x1, y1)
    float4 g_mode;
};
Texture2D g_tex : register(t0);
SamplerState g_point : register(s0);

struct VsOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
};

[RootSignature(ROOT)]
VsOut vs_main(uint id : SV_VertexID) {
    const float2 t = float2(id & 1, id >> 1);
    VsOut o;
    o.pos = float4(lerp(g_rect.x, g_rect.z, t.x), lerp(g_rect.y, g_rect.w, t.y), 0.0, 1.0);
    o.uv = t;
    return o;
}

float3 to_pq(float3 srgb) {
    const float3 lin = srgb <= 0.04045 ? srgb / 12.92 : pow((abs(srgb) + 0.055) / 1.055, 2.4);
    const float3 bt2020 = float3(dot(lin, float3(0.6274, 0.3293, 0.0433)), dot(lin, float3(0.0691, 0.9195, 0.0114)),
                                 dot(lin, float3(0.0164, 0.0880, 0.8956)));
    const float3 y = pow(saturate(bt2020 * g_mode.y / 10000.0), 0.1593017578125);
    return pow((0.8359375 + 18.8515625 * y) / (1.0 + 18.6875 * y), 78.84375);
}

float4 ps_main(VsOut i) : SV_Target {
    float4 c = g_tex.Sample(g_point, i.uv);
    if (g_mode.x > 0.5) c.rgb = to_pq(c.rgb);
    return c;
}
