// SPDX-License-Identifier: MIT

#include "wasapi_stream.hpp"

#include <algorithm>
#include <span>
#include <wrl/implements.h>

namespace tessera::platform::windows {
namespace {

using Microsoft::WRL::ComPtr;

// A running device signals every 10 ms; silence for this long means it is gone. The system usually
// says so much earlier.
constexpr DWORD kDeviceTimeoutMs = 500;
// Periods without a sample to play before the device is stopped.
constexpr unsigned kDryPeriods = 50;
// When a device goes away, Windows needs a moment to name the next default one.
constexpr DWORD kReopenWaitMs = 100;
constexpr unsigned kMaxFailures = 10;

// Tells the thread that the default endpoint changed. The system calls it on a thread of its own.
class EndpointWatcher final
    : public Microsoft::WRL::RuntimeClass<
          Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IMMNotificationClient> {
public:
    explicit EndpointWatcher(std::shared_ptr<WasapiStreamState> state)
        : state_(std::move(state)) {}

    IFACEMETHODIMP OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override {
        if (flow == eRender && role == eConsole) {
            state_->endpoint_changed.store(true, std::memory_order_release);
            // A stopped stream looks when it is started; until then nobody needs to wake.
            if (state_->queue.command().running) {
                state_->wake();
            }
        }
        return S_OK;
    }
    IFACEMETHODIMP OnDeviceStateChanged(LPCWSTR, DWORD) override {
        return S_OK;
    }
    IFACEMETHODIMP OnDeviceAdded(LPCWSTR) override {
        return S_OK;
    }
    IFACEMETHODIMP OnDeviceRemoved(LPCWSTR) override {
        return S_OK;
    }
    IFACEMETHODIMP OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override {
        return S_OK;
    }

private:
    std::shared_ptr<WasapiStreamState> state_;
};

class DeviceLoop {
public:
    explicit DeviceLoop(const std::shared_ptr<WasapiStreamState>& state)
        : state_(state),
          channels_(state->queue.format().channels) {}
    ~DeviceLoop() {
        disconnect();
    }
    DeviceLoop(const DeviceLoop&) = delete;
    DeviceLoop& operator=(const DeviceLoop&) = delete;

    // Until the stream is closed.
    void run() {
        connect();
        for (;;) {
            const hal::AudioStreamQueue::Command command = state_->queue.command();
            if (command.closed) {
                return;
            }
            if (command.generation != generation_) {
                begin_generation(command.generation);
            }
            if (!command.running) {
                pause();
                WaitForSingleObject(state_->command.get(), INFINITE);
                continue;
            }
            if (!play()) {
                wait_for_endpoint();
            }
        }
    }

private:
    void connect() {
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                    IID_PPV_ARGS(&enumerator_)))) {
            return; // the audio service is down; the next call of the owner tries again
        }
        watcher_ = Microsoft::WRL::Make<EndpointWatcher>(state_);
        if (watcher_ != nullptr &&
            FAILED(enumerator_->RegisterEndpointNotificationCallback(watcher_.Get()))) {
            watcher_.Reset(); // playback works, it only does not follow a change
        }
    }

    void disconnect() {
        if (watcher_ != nullptr) {
            (void)enumerator_->UnregisterEndpointNotificationCallback(watcher_.Get());
        }
        watcher_.Reset();
        enumerator_.Reset();
    }

    // Nothing can be played now. Sleeps, without a timer, until something may have changed.
    void wait_for_endpoint() {
        WaitForSingleObject(state_->command.get(), INFINITE);
        if (state_->endpoint_changed.load(std::memory_order_acquire)) {
            return;
        }
        // A play or a seek. One try, with a new connection in case the audio service restarted.
        failures_ = kMaxFailures;
        disconnect();
        connect();
    }

    // The endpoint is gone or no longer the one to play on. A stream that was playing is lost right
    // here and not when the next one is open, so the picture does not wait for it.
    void drop_client() {
        if (started_) {
            state_->queue.mark_lost();
        }
        client_.reset();
        started_ = false;
        state_->dry.store(true, std::memory_order_release);
    }

    void begin_generation(std::uint64_t generation) {
        generation_ = generation;
        base_ = 0;
        pause();
        if (client_ != nullptr && FAILED(client_->reset())) {
            client_.reset();
        }
    }

    void pause() {
        if (started_ && client_ != nullptr && FAILED(client_->stop())) {
            client_.reset();
        }
        started_ = false;
        state_->dry.store(true, std::memory_order_release);
    }

    // One round of a running stream: fill, start, report, wait.
    [[nodiscard]] bool play() {
        if (state_->endpoint_changed.exchange(false, std::memory_order_acq_rel)) {
            drop_client();
            failures_ = 0;
            expected_ = true;
        }
        if (client_ == nullptr && !open()) {
            state_->queue.mark_lost();
            // Only a machine that just lost or got a device has something to wait for.
            return expected_ && retry();
        }
        // Whether the device has something to play after this round.
        bool sounding = false;
        if (FAILED(fill(sounding)) || FAILED(advance(sounding))) {
            // Unplugged, disabled or reset by its driver: the next round opens the new default.
            drop_client();
            state_->queue.mark_lost();
            return retry();
        }
        if (!started_) {
            WaitForSingleObject(state_->command.get(), INFINITE);
            return true;
        }
        const HANDLE events[] = {state_->command.get(), ready_.get()};
        if (WaitForMultipleObjects(2, events, FALSE, kDeviceTimeoutMs) == WAIT_TIMEOUT) {
            drop_client();
            return retry();
        }
        return true;
    }

    [[nodiscard]] bool retry() {
        if (++failures_ > kMaxFailures) {
            return false;
        }
        if (failures_ > 1) {
            WaitForSingleObject(state_->command.get(), kReopenWaitMs);
        }
        return true;
    }

    [[nodiscard]] bool open() {
        started_ = false;
        if (enumerator_ == nullptr || !ready_) {
            return false;
        }
        // A stream that was stopped when its device changed keeps its samples. What the previous
        // device still held is skipped, a few milliseconds at most.
        state_->queue.skip_submitted(generation_);
        base_ = state_->queue.submitted_frames();
        auto opened = state_->open_endpoint.load(std::memory_order_acquire)(
            *enumerator_.Get(), state_->queue.format(), ready_.get());
        if (!opened) {
            return false;
        }
        client_ = std::move(*opened);
        expected_ = true;
        state_->endpoints_opened.fetch_add(1, std::memory_order_relaxed);
        state_->queue.offer_endpoint();
        return true;
    }

    [[nodiscard]] HRESULT fill(bool& sounding) {
        // Set before the last look at the queue: a write that comes after it wakes the thread.
        state_->dry.store(true, std::memory_order_seq_cst);
        std::uint32_t room = 0;
        std::uint32_t held = 0;
        if (const HRESULT result = client_->fill_level(room, held); FAILED(result)) {
            return result;
        }
        sounding = held > 0;
        const std::size_t queued = state_->queue.command().queued_frames;
        const auto frames = static_cast<std::uint32_t>(std::min<std::size_t>(room, queued));
        if (frames == 0) {
            return S_OK;
        }
        std::size_t moved = 0;
        const HRESULT result = client_->write(frames, [&](float* out) {
            moved = state_->queue.pull(generation_, std::span<float>(out, frames * channels_));
            return moved;
        });
        if (moved > 0) {
            sounding = true;
            state_->dry.store(false, std::memory_order_release);
        }
        return result;
    }

    [[nodiscard]] HRESULT advance(bool sounding) {
        if (sounding) {
            dry_periods_ = 0;
        } else if (started_ && ++dry_periods_ >= kDryPeriods) {
            // Nothing to play for half a second: let the device sleep until the next write.
            pause();
            return client_ != nullptr ? S_OK : E_FAIL;
        }
        if (!started_) {
            if (!sounding) {
                return S_OK;
            }
            if (const HRESULT result = client_->start(); FAILED(result)) {
                return result;
            }
            started_ = true;
        }
        std::uint64_t played = 0;
        double at = 0.0;
        if (const HRESULT result = client_->position(played, at); FAILED(result)) {
            return result;
        }
        if (played > 0) {
            failures_ = 0;
        }
        state_->queue.report(generation_, base_ + played, at);
        return S_OK;
    }

    std::shared_ptr<WasapiStreamState> state_;
    std::uint32_t channels_;
    ComPtr<IMMDeviceEnumerator> enumerator_;
    ComPtr<EndpointWatcher> watcher_;
    UniqueHandle ready_ = make_event();
    std::unique_ptr<WasapiClient> client_;
    std::uint64_t generation_ = 0;
    // Frames of this generation that went to an earlier device.
    std::uint64_t base_ = 0;
    unsigned dry_periods_ = 0;
    unsigned failures_ = 0;
    bool started_ = false;
    bool expected_ = false; // there was an endpoint, or the system announced one
};

// Raises the thread to the multimedia class. Loaded by name: avrt.dll is part of every Windows, but
// a link against it would add an import to every application.
class AudioPriority {
public:
    AudioPriority()
        : library_(LoadLibraryExW(L"avrt.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)) {
        using Set = HANDLE(WINAPI*)(LPCWSTR, LPDWORD);
        if (const auto set = library_ != nullptr
                                 ? reinterpret_cast<Set>(reinterpret_cast<void*>(
                                       GetProcAddress(library_, "AvSetMmThreadCharacteristicsW")))
                                 : nullptr) {
            DWORD index = 0;
            task_ = set(L"Audio", &index);
        }
    }
    ~AudioPriority() {
        using Revert = BOOL(WINAPI*)(HANDLE);
        if (task_ != nullptr) {
            if (const auto revert = reinterpret_cast<Revert>(reinterpret_cast<void*>(
                    GetProcAddress(library_, "AvRevertMmThreadCharacteristics")))) {
                (void)revert(task_);
            }
        }
        if (library_ != nullptr) {
            FreeLibrary(library_);
        }
    }
    AudioPriority(const AudioPriority&) = delete;
    AudioPriority& operator=(const AudioPriority&) = delete;

private:
    HMODULE library_;
    HANDLE task_ = nullptr;
};

} // namespace

void run_wasapi_stream(const std::shared_ptr<WasapiStreamState>& state) noexcept {
    try {
        const ComApartment apartment;
        const AudioPriority priority;
        DeviceLoop loop(state);
        loop.run();
    } catch (...) {
        state->queue.mark_lost(); // out of memory; the picture plays on
    }
}

} // namespace tessera::platform::windows
