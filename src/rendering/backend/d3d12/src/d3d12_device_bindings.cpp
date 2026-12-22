// SPDX-License-Identifier: MIT

// Descriptor binding state of D3d12Device: the shader-visible SRV ring, the prebuilt samplers and
// the root-signature cache (split from d3d12_device.cpp for the source-size gate).

#include "d3d12_internal.hpp"

#include <string>

namespace tessera::rendering::d3d12 {

D3D12_GPU_DESCRIPTOR_HANDLE D3d12Device::allocate_srv(D3D12_CPU_DESCRIPTOR_HANDLE source) {
    const std::lock_guard<std::mutex> lock(mutex_);
    auto reap_locked = [this] {
        const std::uint64_t completed = fence_->GetCompletedValue();
        while (!ring_marks_.empty() && ring_marks_.front().value <= completed) {
            ring_safe_ = ring_marks_.front().head;
            ring_marks_.pop_front();
        }
    };
    reap_locked();
    while (ring_head_ + 1 > ring_safe_ + kRingCapacity) {
        if (ring_marks_.empty()) {
            throw std::runtime_error("bind_texture: one command list binds more than " +
                                     std::to_string(kRingCapacity) + " textures");
        }
        // A slot of the oldest in-flight submission is the next to free: wait for it. This is the
        // ring running dry, which means the frame binds far more textures than usual.
        wait_for(ring_marks_.front().value, INFINITE);
        reap_locked();
    }
    const std::uint64_t index = ring_head_ % kRingCapacity;
    ++ring_head_;
    D3D12_CPU_DESCRIPTOR_HANDLE cpu = srv_heap_->GetCPUDescriptorHandleForHeapStart();
    cpu.ptr += static_cast<SIZE_T>(index) * srv_increment_;
    device_->CopyDescriptorsSimple(1, cpu, source, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_GPU_DESCRIPTOR_HANDLE gpu = srv_heap_->GetGPUDescriptorHandleForHeapStart();
    gpu.ptr += index * srv_increment_;
    return gpu;
}

D3D12_GPU_DESCRIPTOR_HANDLE D3d12Device::sampler(rhi::Filter filter,
                                                 rhi::AddressMode address) const {
    const UINT index =
        (filter == rhi::Filter::Linear ? 2U : 0U) + (address == rhi::AddressMode::Repeat ? 1U : 0U);
    D3D12_GPU_DESCRIPTOR_HANDLE gpu = sampler_heap_->GetGPUDescriptorHandleForHeapStart();
    gpu.ptr += static_cast<UINT64>(index) * sampler_increment_;
    return gpu;
}

ComPtr<ID3D12RootSignature> D3d12Device::root_signature(std::uint32_t push_constant_bytes,
                                                        bool texture, bool storage, bool chroma) {
    const std::uint32_t key = push_constant_bytes | (texture ? 0x100U : 0U) |
                              (storage ? 0x200U : 0U) | (chroma ? 0x400U : 0U);
    const std::lock_guard<std::mutex> lock(mutex_);
    if (const auto found = root_signatures_.find(key); found != root_signatures_.end()) {
        return found->second;
    }

    // The order is part of the contract with D3d12Pipeline: constants, SRV table, sampler table,
    // storage root SRV, chroma SRV table. Registers are the portable interface of ADR-049: b0
    // (constants), t1 and s2 (texture and sampler, space 0), the storage buffer at t0 in space 1,
    // and the NV12 chroma plane at t3 (space 0).
    D3D12_ROOT_PARAMETER params[5]{};
    D3D12_DESCRIPTOR_RANGE srv_range{};
    D3D12_DESCRIPTOR_RANGE chroma_range{};
    D3D12_DESCRIPTOR_RANGE sampler_range{};
    UINT count = 0;
    if (push_constant_bytes > 0) {
        params[count].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[count].Constants = {0, 0, push_constant_bytes / 4U};
        params[count].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        ++count;
    }
    if (texture) {
        srv_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        srv_range.NumDescriptors = 1;
        srv_range.BaseShaderRegister = 1;
        srv_range.RegisterSpace = 0;
        srv_range.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
        params[count].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[count].DescriptorTable = {1, &srv_range};
        params[count].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        ++count;
        sampler_range = srv_range;
        sampler_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
        sampler_range.BaseShaderRegister = 2;
        params[count].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[count].DescriptorTable = {1, &sampler_range};
        params[count].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        ++count;
    }
    if (storage) {
        params[count].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        params[count].Descriptor = {0, 1};
        params[count].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        ++count;
    }
    if (chroma) {
        chroma_range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        chroma_range.NumDescriptors = 1;
        chroma_range.BaseShaderRegister = 3;
        chroma_range.RegisterSpace = 0;
        chroma_range.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
        params[count].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[count].DescriptorTable = {1, &chroma_range};
        params[count].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        ++count;
    }
    D3D12_ROOT_SIGNATURE_DESC desc{};
    desc.NumParameters = count;
    desc.pParameters = params;
    desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
    ComPtr<ID3DBlob> blob;
    ComPtr<ID3DBlob> error;
    if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1_0, &blob, &error))) {
        throw std::runtime_error(
            "D3D12SerializeRootSignature failed: " +
            std::string(error != nullptr ? static_cast<const char*>(error->GetBufferPointer())
                                         : "no message"));
    }
    ComPtr<ID3D12RootSignature> root;
    check_hr(device_->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
                                          IID_PPV_ARGS(&root)),
             "CreateRootSignature");
    root_signatures_[key] = root;
    return root;
}

} // namespace tessera::rendering::d3d12
