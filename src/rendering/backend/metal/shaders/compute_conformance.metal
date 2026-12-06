// SPDX-License-Identifier: MIT
//
// The MSL twin of tests/gpu/rhi/compute_conformance.comp (and of the WGSL twin): the same four
// modes, selected by a push constant, with results that are exactly computable on the CPU.
//   mode 0  write indirect-dispatch arguments: out[0..2] = (count, 1, 1)         (1 invocation)
//   mode 1  clear a 16-bin histogram: out[i] = 0 for i < 16
//   mode 2  histogram: atomic_fetch_add(out[in[i] % 16], 1) for i < count
//   mode 3  exclusive prefix sum of in[0..count) into out, one threadgroup, threadgroup memory
//
// A hand-written program, not cross-compiled: the cross step builds vertex and fragment pairs, and
// this fixture exists to prove the Metal compute path, not the cross-compile one. The registry
// records the facts the host needs and MSL cannot declare: the buffers are at buffer(0) and
// buffer(1), the push block at buffer(2), and the threadgroup is 256 x 1 x 1.

#include <metal_stdlib>
using namespace metal;

struct Push {
    uint mode;
    uint count;
};

kernel void compute_conformance_main(device atomic_uint* out_buf [[buffer(0)]],
                                     device const uint* in_buf [[buffer(1)]],
                                     constant Push& pc [[buffer(2)]],
                                     uint i [[thread_position_in_grid]],
                                     uint l [[thread_position_in_threadgroup]]) {
    threadgroup uint scan[256];
    if (pc.mode == 0u) {
        if (i == 0u) {
            atomic_store_explicit(&out_buf[0], pc.count, memory_order_relaxed);
            atomic_store_explicit(&out_buf[1], 1u, memory_order_relaxed);
            atomic_store_explicit(&out_buf[2], 1u, memory_order_relaxed);
        }
    } else if (pc.mode == 1u) {
        if (i < 16u) {
            atomic_store_explicit(&out_buf[i], 0u, memory_order_relaxed);
        }
    } else if (pc.mode == 2u) {
        if (i < pc.count) {
            atomic_fetch_add_explicit(&out_buf[in_buf[i] % 16u], 1u, memory_order_relaxed);
        }
    } else {
        // Hillis-Steele inclusive scan over one threadgroup; the exclusive result is the neighbour.
        scan[l] = l < pc.count ? in_buf[l] : 0u;
        threadgroup_barrier(mem_flags::mem_threadgroup);
        for (uint stride = 1u; stride < 256u; stride <<= 1u) {
            uint add = l >= stride ? scan[l - stride] : 0u;
            threadgroup_barrier(mem_flags::mem_threadgroup);
            scan[l] += add;
            threadgroup_barrier(mem_flags::mem_threadgroup);
        }
        if (l < pc.count) {
            atomic_store_explicit(&out_buf[l], l == 0u ? 0u : scan[l - 1u], memory_order_relaxed);
        }
    }
}
