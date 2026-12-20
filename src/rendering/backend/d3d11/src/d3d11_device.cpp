// SPDX-License-Identifier: MIT

#include "d3d11_internal.hpp"
#include "d3d11_pipeline.hpp"
#include "d3d11_resources.hpp"
#include "d3d11_shader_registry.hpp"
#include "d3d11_swapchain.hpp"
#include "d3d11_targets.hpp"

#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>

static_assert(tessera::rendering::rhi::kRhiVersionMajor == 1,
              "The D3D11 backend implements RHI 1.x");

namespace tessera::rendering::d3d11 {
namespace {

// Feature level 11_0 is the floor (ADR-150): 10_x hardware needs a different shader profile and is
// not an old device worth a second path.
constexpr D3D_FEATURE_LEVEL kLevels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};

struct Opened {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGIAdapter1> adapter;
    bool software = false;
    bool debug_layer = false;
};

// One attempt on `adapter` (null adapter + driver type WARP for the software device). The debug
// layer is requested first and dropped when the Graphics Tools feature is not installed, so
// `validation` degrades to a plain device instead of failing.
bool try_create(IDXGIAdapter1* adapter, D3D_DRIVER_TYPE type, bool validation, Opened& out) {
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    for (const bool debug : {validation, false}) {
        UINT attempt = flags | (debug ? D3D11_CREATE_DEVICE_DEBUG : 0U);
        D3D_FEATURE_LEVEL got{};
        const HRESULT result = D3D11CreateDevice(
            adapter, type, nullptr, attempt, kLevels, static_cast<UINT>(std::size(kLevels)),
            D3D11_SDK_VERSION, &out.device, &got, &out.context);
        if (SUCCEEDED(result)) {
            out.debug_layer = debug;
            return true;
        }
        if (!validation) {
            break;
        }
    }
    return false;
}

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

// Opens a device on the WARP software adapter, the fallback when no hardware qualifies (ADR-150).
bool open_warp(bool validation, Opened& opened) {
    if (!try_create(nullptr, D3D_DRIVER_TYPE_WARP, validation, opened)) {
        return false;
    }
    opened.software = true;
    ComPtr<IDXGIDevice> dxgi_device;
    if (SUCCEEDED(opened.device.As(&dxgi_device))) {
        ComPtr<IDXGIAdapter> base;
        if (SUCCEEDED(dxgi_device->GetAdapter(&base))) {
            base.As(&opened.adapter);
        }
    }
    return true;
}

// TESSERA_D3D11_ADAPTER=warp forces the software adapter (to test the old-device path on a machine
// with a GPU); a number selects the DXGI adapter at that index, like DeviceDesc::device_index.
Opened open_device(const rhi::DeviceDesc& desc) {
    Opened opened;
    int wanted = desc.device_index;
    if (wanted < 0) {
        const std::string text = env_text("TESSERA_D3D11_ADAPTER");
        if (text == "warp") {
            if (open_warp(desc.validation, opened)) {
                return opened;
            }
            throw std::runtime_error("create_d3d11_device: the WARP adapter is unavailable");
        }
        if (!text.empty()) {
            wanted = std::atoi(text.c_str());
        }
    }
    ComPtr<IDXGIFactory1> factory;
    check_hr(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "CreateDXGIFactory1");
    ComPtr<IDXGIFactory6> factory6;
    factory.As(&factory6); // optional: Windows 10 1803+, gives the high-performance ordering

    const auto adapter_at = [&](UINT index, ComPtr<IDXGIAdapter1>& adapter) {
        if (factory6 != nullptr) {
            return SUCCEEDED(factory6->EnumAdapterByGpuPreference(
                index, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)));
        }
        return SUCCEEDED(factory->EnumAdapters1(index, &adapter));
    };

    if (wanted >= 0) {
        ComPtr<IDXGIAdapter1> adapter;
        // A named adapter is enumerated in DXGI order, like the D3D12 backend.
        if (SUCCEEDED(factory->EnumAdapters1(static_cast<UINT>(wanted), &adapter)) &&
            try_create(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, desc.validation, opened)) {
            opened.adapter = adapter;
            return opened;
        }
        throw std::runtime_error("create_d3d11_device: adapter " + std::to_string(wanted) +
                                 " cannot create a feature level 11_0 device");
    }
    for (UINT index = 0;; ++index) {
        ComPtr<IDXGIAdapter1> adapter;
        if (!adapter_at(index, adapter)) {
            break;
        }
        DXGI_ADAPTER_DESC1 info{};
        adapter->GetDesc1(&info);
        if ((info.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0) {
            continue;
        }
        if (try_create(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, desc.validation, opened)) {
            opened.adapter = adapter;
            return opened;
        }
    }
    // No hardware adapter qualifies: WARP, the software rasterizer (ADR-150 item 2).
    if (open_warp(desc.validation, opened)) {
        return opened;
    }
    throw std::runtime_error(
        "create_d3d11_device: no adapter can create a feature level 11_0 device");
}

} // namespace

void throw_hr(HRESULT result, const char* what) {
    char text[64];
    std::snprintf(text, sizeof(text), " failed (HRESULT 0x%08lX)",
                  static_cast<unsigned long>(result));
    throw std::runtime_error(std::string(what) + text);
}

D3d11Device::D3d11Device(ComPtr<ID3D11Device> device, ComPtr<ID3D11DeviceContext> context,
                         ComPtr<IDXGIAdapter1> adapter, bool software, bool debug_layer)
    : device_(std::move(device)),
      context_(std::move(context)),
      adapter_(std::move(adapter)),
      software_(software) {
    if (debug_layer) {
        device_.As(&info_queue_);
    }
}

D3d11Device::~D3d11Device() {
    drain_debug_messages();
}

void D3d11Device::drain_debug_messages() {
    if (info_queue_ == nullptr) {
        return;
    }
    const UINT64 count = info_queue_->GetNumStoredMessages();
    for (UINT64 index = 0; index < count; ++index) {
        SIZE_T length = 0;
        if (FAILED(info_queue_->GetMessage(index, nullptr, &length))) {
            continue;
        }
        std::string storage(length, '\0');
        auto* message = reinterpret_cast<D3D11_MESSAGE*>(storage.data());
        if (SUCCEEDED(info_queue_->GetMessage(index, message, &length)) &&
            message->Severity <= D3D11_MESSAGE_SEVERITY_WARNING) {
            std::fprintf(stderr, "d3d11 debug layer: %s\n", message->pDescription);
        }
    }
    info_queue_->ClearStoredMessages();
}

rhi::RhiCapabilities D3d11Device::capabilities() const {
    return rhi::RhiCapabilities{rhi::Backend::D3D11, rhi::kRhiVersion, timestamp_capability()};
}

rhi::GpuTimestampCapability D3d11Device::timestamp_capability() const {
    if (timestamps_probed_) {
        return timestamp_capability_;
    }
    timestamps_probed_ = true;
    // One disjoint query with one timestamp inside it reports the counter frequency. A driver that
    // cannot (or a disjoint result) leaves the capability unusable, the documented CPU fallback.
    D3D11_QUERY_DESC disjoint_desc{};
    disjoint_desc.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
    D3D11_QUERY_DESC stamp_desc{};
    stamp_desc.Query = D3D11_QUERY_TIMESTAMP;
    ComPtr<ID3D11Query> disjoint;
    ComPtr<ID3D11Query> stamp;
    if (FAILED(device_->CreateQuery(&disjoint_desc, &disjoint)) ||
        FAILED(device_->CreateQuery(&stamp_desc, &stamp))) {
        return timestamp_capability_;
    }
    const auto guard = const_cast<D3d11Device*>(this)->lock();
    context_->Begin(disjoint.Get());
    context_->End(stamp.Get());
    context_->End(disjoint.Get());
    context_->Flush();
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT data{};
    // Bounded poll: a probe must never hang the first caller.
    for (int attempt = 0; attempt < 200; ++attempt) {
        if (context_->GetData(disjoint.Get(), &data, sizeof(data), 0) == S_OK) {
            if (!data.Disjoint && data.Frequency != 0) {
                timestamp_capability_.queries_supported = true;
                timestamp_capability_.queue_supported = true;
                timestamp_capability_.period_ns = 1.0e9 / static_cast<double>(data.Frequency);
            }
            break;
        }
        Sleep(1);
    }
    return timestamp_capability_;
}

void D3d11Device::account(rhi::MemoryCategory category, std::int64_t delta) {
    CategoryCounter& counter = categories_[static_cast<std::size_t>(category)];
    if (delta >= 0) {
        const std::uint64_t live = counter.live.fetch_add(static_cast<std::uint64_t>(delta)) +
                                   static_cast<std::uint64_t>(delta);
        std::uint64_t peak = counter.peak.load();
        while (live > peak && !counter.peak.compare_exchange_weak(peak, live)) {
        }
    } else {
        counter.live.fetch_sub(static_cast<std::uint64_t>(-delta));
    }
}

rhi::DeviceMemoryStats D3d11Device::memory_statistics() const {
    rhi::DeviceMemoryStats stats;
    for (std::size_t index = 0; index < rhi::kMemoryCategoryCount; ++index) {
        stats.categories[index].live_bytes = categories_[index].live.load();
        stats.categories[index].peak_bytes = categories_[index].peak.load();
        const auto category = static_cast<rhi::MemoryCategory>(index);
        const bool buffer = category <= rhi::MemoryCategory::Storage;
        (buffer ? stats.buffer_bytes : stats.image_bytes) += stats.categories[index].live_bytes;
    }
    stats.allocation_bytes = stats.buffer_bytes + stats.image_bytes;
    ComPtr<IDXGIAdapter3> adapter3;
    if (adapter_ != nullptr && SUCCEEDED(adapter_.As(&adapter3))) {
        const DXGI_MEMORY_SEGMENT_GROUP groups[] = {DXGI_MEMORY_SEGMENT_GROUP_LOCAL,
                                                    DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL};
        for (const DXGI_MEMORY_SEGMENT_GROUP group : groups) {
            DXGI_QUERY_VIDEO_MEMORY_INFO info{};
            if (SUCCEEDED(adapter3->QueryVideoMemoryInfo(0, group, &info))) {
                rhi::HeapBudget& heap = stats.heaps.heaps[stats.heaps.count++];
                heap.usage_bytes = info.CurrentUsage;
                heap.budget_bytes = info.Budget;
                heap.device_local = group == DXGI_MEMORY_SEGMENT_GROUP_LOCAL;
            }
        }
        stats.heaps.driver_reported = stats.heaps.count > 0;
    }
    return stats;
}

std::unique_ptr<rhi::Buffer> D3d11Device::create_buffer(const rhi::BufferDesc& desc) {
    return std::make_unique<D3d11Buffer>(*this, desc);
}

std::unique_ptr<rhi::Texture> D3d11Device::create_texture(const rhi::TextureDesc& desc) {
    return std::make_unique<D3d11Texture>(*this, desc);
}

std::unique_ptr<rhi::Pipeline> D3d11Device::create_pipeline(const rhi::PipelineDesc& desc) {
    return std::make_unique<D3d11Pipeline>(*this, desc);
}

std::unique_ptr<rhi::RenderTarget>
D3d11Device::create_render_target(const rhi::RenderTargetDesc& desc) {
    return std::make_unique<D3d11RenderTarget>(*this, desc);
}

std::unique_ptr<rhi::CommandList> D3d11Device::create_command_list() {
    return make_command_list(*this);
}

std::expected<std::unique_ptr<rhi::Swapchain>, rhi::SwapchainError>
D3d11Device::create_swapchain(const rhi::SwapchainDesc& desc) {
    return create_d3d11_swapchain(*this, desc);
}

ComPtr<IDXGIFactory2> D3d11Device::factory() const {
    ComPtr<IDXGIFactory2> factory;
    if (adapter_ != nullptr) {
        adapter_->GetParent(IID_PPV_ARGS(&factory));
    }
    return factory;
}

bool D3d11Device::tearing_supported() const {
    ComPtr<IDXGIFactory5> factory5;
    if (adapter_ == nullptr || FAILED(adapter_->GetParent(IID_PPV_ARGS(&factory5)))) {
        return false;
    }
    BOOL allowed = FALSE;
    return SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allowed,
                                                   sizeof(allowed))) &&
           allowed != FALSE;
}

void D3d11Device::wait_idle() {
    const auto guard = lock();
    context_->Flush();
    drain_debug_messages();
}

bool D3d11Device::supports_sample_count(rhi::TextureFormat format, std::uint32_t count) const {
    if (count == 1) {
        return true;
    }
    const DXGI_FORMAT dxgi = dxgi_format(format);
    UINT levels = 0;
    return count == 4 && dxgi != DXGI_FORMAT_UNKNOWN &&
           SUCCEEDED(device_->CheckMultisampleQualityLevels(dxgi, count, &levels)) && levels > 0;
}

D3d11Pipeline& D3d11Device::blit_pipeline() {
    if (blit_pipeline_ == nullptr) {
        rhi::PipelineDesc desc;
        desc.shader_id = "tessera_d3d11_blit";
        desc.blend = rhi::BlendMode::None;
        blit_pipeline_ = std::make_unique<D3d11Pipeline>(*this, desc);
    }
    return *blit_pipeline_;
}

ID3D11SamplerState* D3d11Device::blit_sampler(rhi::Filter filter) {
    ComPtr<ID3D11SamplerState>& sampler = blit_samplers_[filter == rhi::Filter::Linear ? 1 : 0];
    if (sampler == nullptr) {
        sampler = make_sampler(*this, filter, rhi::AddressMode::ClampToEdge);
    }
    return sampler.Get();
}

bool D3d11Device::supports_dual_source_blend() const {
    return find_dxbc_program("batched2d_lcd") != nullptr;
}

bool D3d11Device::check_lost() const {
    return FAILED(device_->GetDeviceRemovedReason());
}

rhi::DeviceStatus D3d11Device::status() const {
    return FAILED(device_->GetDeviceRemovedReason()) ? rhi::DeviceStatus::Lost
                                                     : rhi::DeviceStatus::Ready;
}

rhi::DeviceIdentity D3d11Device::device_identity() const {
    rhi::DeviceIdentity identity;
    identity.backend = rhi::Backend::D3D11;
    DXGI_ADAPTER_DESC1 desc{};
    if (adapter_ == nullptr || FAILED(adapter_->GetDesc1(&desc))) {
        return identity;
    }
    identity.vendor_id = desc.VendorId;
    identity.device_id = desc.DeviceId;
    const std::uint64_t luid =
        (static_cast<std::uint64_t>(static_cast<std::uint32_t>(desc.AdapterLuid.HighPart)) << 32U) |
        desc.AdapterLuid.LowPart;
    for (std::size_t index = 0; index < 8; ++index) {
        identity.device_uuid[index] = static_cast<std::uint8_t>((luid >> (index * 8U)) & 0xFFU);
    }
    return identity;
}

std::unique_ptr<rhi::Device> create_d3d11_device(const rhi::DeviceDesc& desc) {
    if (desc.backend != rhi::Backend::D3D11) {
        throw std::invalid_argument("create_d3d11_device: desc.backend is not Backend::D3D11");
    }
    Opened opened = open_device(desc);
    return std::make_unique<D3d11Device>(std::move(opened.device), std::move(opened.context),
                                         std::move(opened.adapter), opened.software,
                                         opened.debug_layer);
}

bool d3d11_available() {
    try {
        rhi::DeviceDesc desc;
        desc.backend = rhi::Backend::D3D11;
        (void)open_device(desc);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

std::vector<std::string_view> d3d11_shader_ids() {
    return dxbc_shader_ids();
}

bool d3d11_is_software(const rhi::Device& device) {
    return device.backend() == rhi::Backend::D3D11 &&
           static_cast<const D3d11Device&>(device).software();
}

} // namespace tessera::rendering::d3d11
