// SPDX-License-Identifier: MIT

#include "d3d12_command_list.hpp"
#include "d3d12_internal.hpp"
#include "d3d12_resources.hpp"
#include "d3d12_shader_registry.hpp"
#include "d3d12_swapchain.hpp"
#include "tessera/rendering/gpu/shader_ids.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>

static_assert(tessera::rendering::rhi::kRhiVersionMajor == 1,
              "The D3D12 backend implements RHI 1.x");

namespace tessera::rendering::d3d12 {
namespace {

std::string env_text(const char* name) {
    char* value = nullptr;
    std::size_t length = 0;
    std::string text;
    if (_dupenv_s(&value, &length, name) == 0 && value != nullptr) {
        text = value;
        std::free(value);
    }
    return text;
}

// With the debug layer on, its messages go to stderr (the layer's own channel is the debugger's
// output window, which a test run does not have).
void CALLBACK print_debug_message(D3D12_MESSAGE_CATEGORY, D3D12_MESSAGE_SEVERITY severity,
                                  D3D12_MESSAGE_ID, LPCSTR text, void*) {
    if (severity <= D3D12_MESSAGE_SEVERITY_WARNING) {
        std::fprintf(stderr, "d3d12 debug layer: %s\n", text);
    }
}

ComPtr<ID3D12Device> try_create(IDXGIAdapter1* adapter) {
    ComPtr<ID3D12Device> device;
    if (FAILED(D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)))) {
        return nullptr;
    }
    ComPtr<ID3D12InfoQueue1> queue;
    if (SUCCEEDED(device.As(&queue))) {
        DWORD cookie = 0;
        queue->RegisterMessageCallback(print_debug_message, D3D12_MESSAGE_CALLBACK_FLAG_NONE,
                                       nullptr, &cookie);
    }
    return device;
}

struct Opened {
    ComPtr<IDXGIFactory6> factory;
    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<ID3D12Device> device;
    bool software = false;
};

// Hardware first (the adapter the caller named, else the one named by TESSERA_D3D12_ADAPTER, else
// the high-performance one), then any other hardware adapter, then WARP.
Opened open_device(const rhi::DeviceDesc& desc) {
    UINT factory_flags = 0;
    if (desc.validation || !env_text("TESSERA_D3D12_VALIDATION").empty()) {
        ComPtr<ID3D12Debug> debug;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) {
            debug->EnableDebugLayer();
            // TESSERA_D3D12_VALIDATION=gpu adds GPU-based validation (descriptor and resource
            // state checks while the GPU runs). Slow: for WARP and test runs.
            ComPtr<ID3D12Debug1> debug1;
            if (env_text("TESSERA_D3D12_VALIDATION") == "gpu" && SUCCEEDED(debug.As(&debug1))) {
                debug1->SetEnableGPUBasedValidation(TRUE);
            }
            factory_flags |= DXGI_CREATE_FACTORY_DEBUG;
        }
    }
    Opened opened;
    check_hr(CreateDXGIFactory2(factory_flags, IID_PPV_ARGS(&opened.factory)),
             "CreateDXGIFactory2");

    if (!env_text("TESSERA_D3D12_VERBOSE").empty()) {
        for (UINT index = 0;; ++index) {
            ComPtr<IDXGIAdapter1> listed;
            if (FAILED(opened.factory->EnumAdapters1(index, &listed))) {
                break;
            }
            DXGI_ADAPTER_DESC1 info{};
            listed->GetDesc1(&info);
            std::fprintf(stderr, "d3d12 adapter %u: %ls (vendor 0x%04X device 0x%04X)\n", index,
                         info.Description, info.VendorId, info.DeviceId);
        }
    }
    int wanted = desc.device_index;
    bool force_warp = false;
    if (wanted < 0) {
        const std::string text = env_text("TESSERA_D3D12_ADAPTER");
        if (text == "warp") {
            force_warp = true;
        } else if (!text.empty()) {
            wanted = std::atoi(text.c_str());
        }
    }
    if (wanted >= 0) {
        ComPtr<IDXGIAdapter1> adapter;
        if (SUCCEEDED(opened.factory->EnumAdapters1(static_cast<UINT>(wanted), &adapter))) {
            if (ComPtr<ID3D12Device> device = try_create(adapter.Get())) {
                DXGI_ADAPTER_DESC1 info{};
                adapter->GetDesc1(&info);
                opened.adapter = adapter;
                opened.device = device;
                opened.software = (info.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
                return opened;
            }
        }
        throw std::runtime_error("create_d3d12_device: adapter " + std::to_string(wanted) +
                                 " cannot create a D3D12 device");
    }
    for (UINT index = 0; !force_warp; ++index) {
        ComPtr<IDXGIAdapter1> adapter;
        if (FAILED(opened.factory->EnumAdapterByGpuPreference(
                index, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)))) {
            break;
        }
        DXGI_ADAPTER_DESC1 info{};
        adapter->GetDesc1(&info);
        if ((info.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0) {
            continue;
        }
        if (ComPtr<ID3D12Device> device = try_create(adapter.Get())) {
            opened.adapter = adapter;
            opened.device = device;
            return opened;
        }
    }
    ComPtr<IDXGIAdapter1> warp;
    if (SUCCEEDED(opened.factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)))) {
        if (ComPtr<ID3D12Device> device = try_create(warp.Get())) {
            opened.adapter = warp;
            opened.device = device;
            opened.software = true;
            return opened;
        }
    }
    throw std::runtime_error("create_d3d12_device: no adapter can create a D3D12 device");
}

} // namespace

void throw_hr(HRESULT result, const char* what) {
    char text[64];
    std::snprintf(text, sizeof(text), " failed (HRESULT 0x%08lX)",
                  static_cast<unsigned long>(result));
    throw std::runtime_error(std::string(what) + text);
}

D3d12Device::D3d12Device(ComPtr<IDXGIFactory6> factory, ComPtr<IDXGIAdapter1> adapter,
                         ComPtr<ID3D12Device> device, bool software_adapter)
    : factory_(std::move(factory)),
      adapter_(std::move(adapter)),
      device_(std::move(device)),
      software_(software_adapter),
      rtv_pool_(device_.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_RTV),
      srv_pool_(device_.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV) {
    D3D12_COMMAND_QUEUE_DESC queue_desc{};
    queue_desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    check_hr(device_->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue_)), "CreateCommandQueue");
    check_hr(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)), "CreateFence");

    D3D12_DESCRIPTOR_HEAP_DESC heap{};
    heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    heap.NumDescriptors = static_cast<UINT>(kRingCapacity);
    heap.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    check_hr(device_->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&srv_heap_)), "srv ring heap");
    srv_increment_ =
        device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    // Four samplers cover every Filter x AddressMode a texture or target can ask for.
    heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER;
    heap.NumDescriptors = 4;
    check_hr(device_->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&sampler_heap_)), "sampler heap");
    sampler_increment_ =
        device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
    D3D12_CPU_DESCRIPTOR_HANDLE cpu = sampler_heap_->GetCPUDescriptorHandleForHeapStart();
    for (UINT index = 0; index < 4; ++index) {
        const bool linear = (index / 2U) != 0U;
        const bool repeat = (index % 2U) != 0U;
        D3D12_SAMPLER_DESC sampler{};
        sampler.Filter = linear ? D3D12_FILTER_MIN_MAG_MIP_LINEAR : D3D12_FILTER_MIN_MAG_MIP_POINT;
        const D3D12_TEXTURE_ADDRESS_MODE mode =
            repeat ? D3D12_TEXTURE_ADDRESS_MODE_WRAP : D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.AddressU = mode;
        sampler.AddressV = mode;
        sampler.AddressW = mode;
        sampler.MaxLOD = D3D12_FLOAT32_MAX;
        sampler.MaxAnisotropy = 1;
        sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
        device_->CreateSampler(&sampler, cpu);
        cpu.ptr += sampler_increment_;
    }

    fence_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    BOOL tearing = FALSE;
    if (SUCCEEDED(factory_->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing,
                                                sizeof(tearing)))) {
        tearing_ = tearing != FALSE;
    }
    initialize_pipeline_library();
}

D3d12Device::~D3d12Device() {
    // Teardown only: drain the queue so retired objects can be released.
    wait_for(submitted_.load(), 5000);
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        retired_.clear();
    }
    if (fence_event_ != nullptr) {
        CloseHandle(fence_event_);
    }
}

rhi::Backend D3d12Device::backend() const {
    return rhi::Backend::D3D12;
}

rhi::RhiCapabilities D3d12Device::capabilities() const {
    return rhi::RhiCapabilities{rhi::Backend::D3D12, rhi::kRhiVersion, timestamp_capability()};
}

bool D3d12Device::supports_sample_count(rhi::TextureFormat format,
                                        std::uint32_t sample_count) const {
    if (sample_count == 1U) {
        return true;
    }
    if (sample_count != 4U) {
        return false;
    }
    D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS levels{};
    levels.Format = dxgi_format(format);
    levels.SampleCount = 4;
    if (FAILED(device_->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &levels,
                                            sizeof(levels)))) {
        return false;
    }
    return levels.NumQualityLevels > 0;
}

bool D3d12Device::supports_dual_source_blend() const {
    // D3D12 can blend with SRC1 factors, but no dual-output pixel shader is cross-compiled yet
    // (the LCD program is not in the cross list), so the honest answer is false and callers keep
    // grayscale coverage.
    return false;
}

bool D3d12Device::supports_texture_mipmaps(rhi::TextureFormat /*format*/) const {
    return false;
}

bool D3d12Device::supports_storage_buffers() const {
    return true;
}

rhi::ExternalTextureCaps D3d12Device::external_texture_caps() const {
    if (software_) {
        // The issue's WARP acceptance rule: report unsupported, and import answers Unsupported
        // rather than letting OpenSharedHandle fail on a software adapter.
        return {};
    }
    rhi::ExternalTextureCaps caps;
    caps.d3d11_texture = true;
    caps.d3d12_resource = true;
    caps.bgra8 = true;
    caps.rgba8 = true;
    caps.nv12 = true;
    // Feature level 11_0 guarantees the NV12 plane views; the program is in the DXIL table.
    caps.nv12_sampling = find_dxil_program(rendering::gpu::kBatched2dNv12ShaderId) != nullptr;
    // P010 is optional at every feature level.
    D3D12_FEATURE_DATA_FORMAT_SUPPORT p010{DXGI_FORMAT_P010, {}, {}};
    caps.p010 = SUCCEEDED(device_->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &p010,
                                                       sizeof(p010))) &&
                (p010.Support1 & D3D12_FORMAT_SUPPORT1_SHADER_SAMPLE) != 0;
    caps.fence_sync = true;
    DXGI_ADAPTER_DESC1 desc{};
    if (adapter_ != nullptr && SUCCEEDED(adapter_->GetDesc1(&desc))) {
        caps.adapter_luid = luid_value(desc.AdapterLuid);
    }
    return caps;
}

rhi::DeviceStatus D3d12Device::status() const {
    return lost_.load() ? rhi::DeviceStatus::Lost : rhi::DeviceStatus::Ready;
}

bool D3d12Device::check_lost() {
    if (lost_.load()) {
        return true;
    }
    const HRESULT reason = device_->GetDeviceRemovedReason();
    if (FAILED(reason)) {
        lost_.store(true);
        if (!env_text("TESSERA_D3D12_VERBOSE").empty()) {
            std::fprintf(stderr, "d3d12: device removed, reason 0x%08lX\n",
                         static_cast<unsigned long>(reason));
        }
        return true;
    }
    return false;
}

std::uint64_t D3d12Device::execute(ID3D12CommandList* list) {
    const std::lock_guard<std::mutex> lock(mutex_);
    ID3D12CommandList* lists[] = {list};
    queue_->ExecuteCommandLists(1, lists);
    const std::uint64_t value = submitted_.load() + 1;
    check_hr(queue_->Signal(fence_.Get(), value), "ID3D12CommandQueue::Signal");
    submitted_.store(value);
    ring_marks_.push_back({value, ring_head_});
    return value;
}

bool D3d12Device::is_reached(std::uint64_t value) const {
    return fence_->GetCompletedValue() >= value;
}

bool D3d12Device::wait_for(std::uint64_t value, std::uint64_t timeout_ms) {
    if (value == 0 || is_reached(value)) {
        return true;
    }
    if (timeout_ms == 0) {
        return false;
    }
    HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (event == nullptr) {
        return false;
    }
    bool reached = false;
    if (SUCCEEDED(fence_->SetEventOnCompletion(value, event))) {
        const DWORD ms = timeout_ms >= INFINITE ? INFINITE : static_cast<DWORD>(timeout_ms);
        reached = WaitForSingleObject(event, ms) == WAIT_OBJECT_0;
    }
    CloseHandle(event);
    if (!reached) {
        check_lost();
    }
    return reached || is_reached(value);
}

void D3d12Device::wait_idle() {
    wait_for(submitted_.load(), INFINITE);
    reap();
}

void D3d12Device::retire(ComPtr<IUnknown> object) {
    if (object == nullptr) {
        return;
    }
    const std::lock_guard<std::mutex> lock(mutex_);
    const std::uint64_t value = submitted_.load();
    if (value == 0 || is_reached(value)) {
        return;
    }
    retired_.push_back({value, std::move(object)});
}

void D3d12Device::reap() {
    const std::lock_guard<std::mutex> lock(mutex_);
    const std::uint64_t completed = fence_->GetCompletedValue();
    while (!retired_.empty() && retired_.front().value <= completed) {
        retired_.pop_front();
    }
    while (!ring_marks_.empty() && ring_marks_.front().value <= completed) {
        ring_safe_ = ring_marks_.front().head;
        ring_marks_.pop_front();
    }
}

void D3d12Device::submit_upload(const std::function<void(ID3D12GraphicsCommandList*)>& record,
                                std::vector<ComPtr<IUnknown>> keep_alive) {
    if (lost_.load()) {
        return;
    }
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    check_hr(
        device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)),
        "CreateCommandAllocator(upload)");
    check_hr(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
                                        IID_PPV_ARGS(&list)),
             "CreateCommandList(upload)");
    record(list.Get());
    check_hr(list->Close(), "Close(upload)");
    execute(list.Get());
    retire(allocator);
    retire(list);
    for (ComPtr<IUnknown>& object : keep_alive) {
        retire(std::move(object));
    }
    reap();
}

std::unique_ptr<rhi::CommandList> D3d12Device::create_command_list() {
    return std::make_unique<D3d12CommandList>(*this);
}

std::unique_ptr<rhi::Buffer> D3d12Device::create_buffer(const rhi::BufferDesc& desc) {
    return std::make_unique<D3d12Buffer>(*this, desc);
}

std::unique_ptr<rhi::Texture> D3d12Device::create_texture(const rhi::TextureDesc& desc) {
    return std::make_unique<D3d12Texture>(*this, desc);
}

std::unique_ptr<rhi::Pipeline> D3d12Device::create_pipeline(const rhi::PipelineDesc& desc) {
    return std::make_unique<D3d12Pipeline>(*this, desc);
}

std::unique_ptr<rhi::RenderTarget>
D3d12Device::create_render_target(const rhi::RenderTargetDesc& desc) {
    return std::make_unique<D3d12RenderTarget>(*this, desc);
}

std::expected<std::unique_ptr<rhi::Swapchain>, rhi::SwapchainError>
D3d12Device::create_swapchain(const rhi::SwapchainDesc& desc) {
    return create_d3d12_swapchain(*this, desc);
}

std::unique_ptr<rhi::Device> create_d3d12_device(const rhi::DeviceDesc& desc) {
    if (desc.backend != rhi::Backend::D3D12) {
        throw std::invalid_argument("create_d3d12_device: desc.backend is not Backend::D3D12");
    }
    Opened opened = open_device(desc);
    return std::make_unique<D3d12Device>(std::move(opened.factory), std::move(opened.adapter),
                                         std::move(opened.device), opened.software);
}

bool d3d12_available() {
    try {
        rhi::DeviceDesc desc;
        desc.backend = rhi::Backend::D3D12;
        return open_device(desc).device != nullptr;
    } catch (const std::exception&) {
        return false;
    }
}

DescriptorPool::DescriptorPool(ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE type)
    : device_(device),
      type_(type),
      increment_(device->GetDescriptorHandleIncrementSize(type)) {}

D3D12_CPU_DESCRIPTOR_HANDLE DescriptorPool::allocate() {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (free_.empty()) {
        constexpr UINT kChunk = 256;
        D3D12_DESCRIPTOR_HEAP_DESC desc{};
        desc.Type = type_;
        desc.NumDescriptors = kChunk;
        ComPtr<ID3D12DescriptorHeap> heap;
        check_hr(device_->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap)), "CreateDescriptorHeap");
        const SIZE_T start = heap->GetCPUDescriptorHandleForHeapStart().ptr;
        for (UINT index = kChunk; index > 0; --index) {
            free_.push_back(start + static_cast<SIZE_T>(index - 1) * increment_);
        }
        heaps_.push_back(std::move(heap));
    }
    const D3D12_CPU_DESCRIPTOR_HANDLE handle{free_.back()};
    free_.pop_back();
    return handle;
}

void DescriptorPool::release(D3D12_CPU_DESCRIPTOR_HANDLE handle) {
    if (handle.ptr == 0) {
        return;
    }
    const std::lock_guard<std::mutex> lock(mutex_);
    free_.push_back(handle.ptr);
}

} // namespace tessera::rendering::d3d12
