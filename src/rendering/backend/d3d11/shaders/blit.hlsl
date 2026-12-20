// SPDX-License-Identifier: MIT
//
// The D3D11 backend's own scaled copy (CommandList::blit_target): D3D11 has no stretching copy
// command, so a blit is one fullscreen-triangle draw that samples the source over the destination's
// whole extent. Authored in HLSL, not GLSL: it is private to this backend, reads no push constants
// and has no counterpart on another API. Built to DXBC by fxc at build time, like the cross-compiled
// programs. The image and sampler registers match the portable map (t1, s2) so a blit binds them
// the way a sampled bind does.

Texture2D<float4> source_image : register(t1);
SamplerState source_sampler : register(s2);

struct VertexOutput {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

VertexOutput vs_main(uint vertex : SV_VertexID) {
    // (0,0), (2,0), (0,2): one triangle covering the unit square once clipped.
    const float2 uv = float2((vertex << 1) & 2, vertex & 2);
    VertexOutput output;
    output.position = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);
    output.uv = uv;
    return output;
}

float4 ps_main(VertexOutput input) : SV_Target0 {
    return source_image.Sample(source_sampler, input.uv);
}
