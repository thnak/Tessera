// SPDX-License-Identifier: MIT
//
// Copies one plane of a decoded picture into a texture of its own (plane_splitter.hpp). The view
// chooses the plane; an 8-bit or 16-bit UNORM value passes through a float unchanged. Writes past
// the target's edge are dropped by the API.

Texture2D<float4> plane : register(t0);
RWTexture2D<unorm float4> target : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    target[id.xy] = plane.Load(int3(id.xy, 0));
}
