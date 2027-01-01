// SPDX-License-Identifier: MIT

#include "notification_freedesktop_bus.hpp"
#include "tessera/appfw/notification_freedesktop.hpp"
#include "tessera/dbus/reply.hpp"
#include "tessera/runtime/steady_clock.hpp"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace tessera::appfw {
namespace {

using detail::notify_text;
using detail::NotifyBus;
using detail::NotifyMessage;

constexpr std::string_view kName = "org.freedesktop.Notifications";
constexpr std::string_view kPath = "/org/freedesktop/Notifications";
constexpr std::string_view kDaemonPath = "/org/freedesktop/DBus";
// The action key a server invokes for a tap on the body.
constexpr std::string_view kDefaultAction = "default";
// The codec bounds one string at `dbus::kMaxWireText`, and a message's other fields are small.
constexpr std::size_t kMaxText = dbus::kMaxWireText;
constexpr std::size_t kMaxActions = 8;
// How long the worker parks between signals; `interrupt` ends the wait when there is work.
constexpr int kParkMs = 60'000;

const runtime::Clock& default_clock() {
    static const runtime::SteadyClock clock;
    return clock;
}

struct Job {
    enum class Kind : std::uint8_t { Post, Close, CloseAll };
    Kind kind = Kind::Post;
    NotificationRequest request; // Close uses only the id
};

// What a tap needs, kept while the server may still show the notification.
struct Tracked {
    std::string id;
    std::string link;
    std::vector<std::string> actions;
};

} // namespace

struct FreedesktopNotificationBackend::Impl {
    explicit Impl(FreedesktopNotificationConfig value)
        : config(std::move(value)),
          transport(config.transport_factory ? config.transport_factory()
                                             : dbus::create_unix_socket_transport()),
          bus(transport.get(), config.clock != nullptr ? *config.clock : default_clock(),
              {config.read_timeout_ms, config.call_polls, config.call_seconds}, stop) {
        bus.set_signal_handler([this](const NotifyMessage& m) { on_signal(m); });
        if (transport == nullptr) {
            unavailable = true;
        }
    }

    // --- shared with the UI thread, under `mutex` ---------------------------------------------
    mutable std::mutex mutex;
    std::condition_variable stopped;
    std::deque<Job> jobs;
    std::vector<Tracked> tracked;
    std::deque<NotificationActivation> activations;
    std::size_t failed = 0;
    bool unavailable = false; // no bus, or no notification server
    std::atomic<bool> stop{false};

    // --- worker only --------------------------------------------------------------------------
    FreedesktopNotificationConfig config;
    std::unique_ptr<dbus::Transport> transport;
    NotifyBus bus;
    bool opened = false;
    std::string owner; // unique name of the server
    bool server_actions = true;
    bool body_markup = false;
    bool capabilities_stale = false;
    std::map<std::string, std::uint32_t, std::less<>> server_ids;
    std::thread worker;

    void enqueue(Job job) {
        jobs.push_back(std::move(job));
        if (transport != nullptr) {
            transport->interrupt();
        }
    }

    void set_unavailable(bool value) {
        const std::lock_guard lock(mutex);
        unavailable = value;
    }

    void open() {
        opened = true;
        dbus::SessionEnvironment environment = config.environment;
        if (environment.session_bus_address.empty() && environment.runtime_dir.empty()) {
            environment = dbus::read_session_environment();
        }
        const auto address = dbus::session_bus_address(environment);
        if (!address || !bus.open(*address)) {
            set_unavailable(true);
            return;
        }
        add_match("type='signal',sender='org.freedesktop.Notifications',"
                  "path='/org/freedesktop/Notifications'");
        add_match("type='signal',sender='org.freedesktop.DBus',member='NameOwnerChanged',"
                  "arg0='org.freedesktop.Notifications'");
        resolve_server();
    }

    void add_match(std::string_view rule) {
        (void)bus.call({dbus::kBusDaemonName, kDaemonPath, dbus::kBusDaemonName, "AddMatch", "s",
                        [rule](dbus::MessageWriter& w) { w.write_string(rule); }},
                       {});
    }

    // Starts the server if it is activatable and learns who owns the name.
    void resolve_server() {
        (void)bus.call({dbus::kBusDaemonName, kDaemonPath, dbus::kBusDaemonName,
                        "StartServiceByName", "su",
                        [](dbus::MessageWriter& w) {
                            w.write_string(kName);
                            w.write_uint32(0);
                        }},
                       {});
        const auto reply =
            bus.call({dbus::kBusDaemonName, kDaemonPath, dbus::kBusDaemonName, "GetNameOwner", "s",
                      [](dbus::MessageWriter& w) { w.write_string(kName); }},
                     {});
        owner.clear();
        if (reply && reply->header.type == dbus::MessageType::MethodReturn) {
            owner = std::string(reply->reader().read_string());
        }
        if (!owner.empty()) {
            query_capabilities();
        }
        set_unavailable(owner.empty());
    }

    void query_capabilities() {
        capabilities_stale = false;
        const auto reply = bus.call({kName, kPath, kName, "GetCapabilities", "", {}}, owner);
        if (!reply || reply->header.type != dbus::MessageType::MethodReturn) {
            return;
        }
        auto reader = reply->reader();
        if (!reader.read_array_header('s')) {
            return;
        }
        bool actions = false;
        bool markup = false;
        while (!reader.array_done() && !reader.failed()) {
            const std::string_view capability = reader.read_string();
            actions = actions || capability == "actions";
            markup = markup || capability == "body-markup";
        }
        server_actions = actions;
        body_markup = markup;
    }

    void run_job(const Job& job) {
        if (job.kind == Job::Kind::Post) {
            notify(job.request);
        } else if (job.kind == Job::Kind::Close) {
            close_one(job.request.id);
        } else {
            while (!server_ids.empty()) {
                close_one(std::string(server_ids.begin()->first));
            }
        }
    }

    void close_one(const std::string& id) {
        const auto it = server_ids.find(id);
        if (it == server_ids.end()) {
            return;
        }
        const std::uint32_t server_id = it->second;
        server_ids.erase(it);
        if (!owner.empty()) {
            (void)bus.call({kName, kPath, kName, "CloseNotification", "u",
                            [server_id](dbus::MessageWriter& w) { w.write_uint32(server_id); }},
                           owner);
        }
    }

    void notify(const NotificationRequest& request) {
        if (owner.empty() && bus.connected()) {
            resolve_server();
        } else if (capabilities_stale) {
            query_capabilities();
        }
        std::optional<NotifyMessage> reply;
        if (!owner.empty()) {
            const auto previous = server_ids.find(request.id);
            const std::uint32_t replaces = previous == server_ids.end() ? 0 : previous->second;
            reply = bus.call({kName, kPath, kName, "Notify", "susssasa{sv}i",
                              [&](dbus::MessageWriter& w) { write_notify(w, request, replaces); }},
                             owner);
        }
        std::uint32_t server_id = 0;
        if (reply && reply->header.type == dbus::MessageType::MethodReturn) {
            server_id = reply->reader().read_uint32();
        }
        if (server_id != 0) {
            server_ids[request.id] = server_id;
            return;
        }
        const std::lock_guard lock(mutex);
        ++failed;
    }

    void write_notify(dbus::MessageWriter& w, const NotificationRequest& request,
                      std::uint32_t replaces) const {
        w.write_string(notify_text(config.app_name, kMaxText));
        w.write_uint32(replaces);
        w.write_string(notify_text(config.app_icon, kMaxText));
        w.write_string(notify_text(request.title, kMaxText));
        w.write_string(notify_text(request.body, kMaxText, body_markup));
        // Pairs of key and label. The default key makes a tap on the body reach us.
        w.begin_array('s');
        if (server_actions) {
            w.write_string(kDefaultAction);
            w.write_string("Open");
            const std::size_t count = std::min(request.actions.size(), kMaxActions);
            for (std::size_t i = 0; i < count; ++i) {
                w.write_string(notify_text(request.actions[i].id, kMaxText));
                w.write_string(notify_text(request.actions[i].title, kMaxText));
            }
        }
        w.end_array();
        const bool silent =
            std::ranges::any_of(config.channels, [&](const NotificationChannel& channel) {
                return channel.silent && channel.id == request.channel;
            });
        w.begin_array('{');
        if (silent) {
            w.begin_struct();
            w.write_string("suppress-sound");
            w.write_variant("b", [](dbus::MessageWriter& v) { v.write_bool(true); });
        }
        if (!config.desktop_entry.empty()) {
            w.begin_struct();
            w.write_string("desktop-entry");
            w.write_variant("s", [&](dbus::MessageWriter& v) {
                v.write_string(notify_text(config.desktop_entry, kMaxText));
            });
        }
        w.end_array();
        w.write_int32(-1); // the server's default expiry
    }

    // Under `mutex`. A queued replacement keeps the record: it is about the notification to come.
    void forget_unless_queued(const std::string& id) {
        if (std::ranges::none_of(jobs, [&](const Job& job) { return job.request.id == id; })) {
            std::erase_if(tracked, [&](const Tracked& t) { return t.id == id; });
        }
    }

    void on_signal(const NotifyMessage& message) {
        const dbus::MessageHeader& h = message.header;
        auto reader = message.reader();
        if (h.sender == dbus::kBusDaemonName && h.member == "NameOwnerChanged" &&
            h.signature == "sss") {
            if (reader.read_string() != kName) {
                return;
            }
            (void)reader.read_string();
            const std::string next(reader.read_string());
            if (reader.failed() || next == owner) {
                return;
            }
            // A new server knows none of the old ids.
            owner = next;
            capabilities_stale = !owner.empty();
            const std::lock_guard lock(mutex);
            for (const auto& entry : server_ids) {
                forget_unless_queued(entry.first);
            }
            server_ids.clear();
            unavailable = owner.empty();
            return;
        }
        if (owner.empty() || h.sender != owner || h.interface != kName || h.path != kPath) {
            return;
        }
        const bool invoked = h.member == "ActionInvoked" && h.signature == "us";
        const bool closed = h.member == "NotificationClosed" && h.signature == "uu";
        if (!invoked && !closed) {
            return;
        }
        const std::uint32_t server_id = reader.read_uint32();
        const auto it = std::ranges::find_if(
            server_ids, [server_id](const auto& entry) { return entry.second == server_id; });
        if (reader.failed() || it == server_ids.end()) {
            return; // another application's notification
        }
        if (closed) {
            const std::lock_guard lock(mutex);
            forget_unless_queued(it->first);
            server_ids.erase(it);
            return;
        }
        activate(it->first, reader.read_string());
    }

    void activate(const std::string& id, std::string_view key) {
        {
            const std::lock_guard lock(mutex);
            const auto record = std::ranges::find(tracked, id, &Tracked::id);
            if (record == tracked.end() || config.max_activations == 0) {
                return;
            }
            if (key != kDefaultAction &&
                std::ranges::find(record->actions, key) == record->actions.end()) {
                return; // a key we never offered
            }
            if (activations.size() >= config.max_activations) {
                activations.pop_front();
            }
            NotificationActivation activation;
            activation.notification_id = id;
            activation.action_id = key == kDefaultAction ? std::string() : std::string(key);
            activation.link = record->link;
            activations.push_back(std::move(activation));
        }
        if (config.wake) {
            config.wake();
        }
    }

    // Sends what is queued, then reads the bus once.
    void step(int timeout_ms) {
        if (!opened && transport != nullptr) {
            open();
        }
        for (;;) {
            Job job;
            {
                const std::lock_guard lock(mutex);
                if (jobs.empty()) {
                    break;
                }
                job = std::move(jobs.front());
                jobs.pop_front();
                if (!bus.connected()) {
                    failed += job.kind == Job::Kind::Post ? 1 : 0;
                    continue;
                }
            }
            run_job(job);
            if (stop.load()) {
                return;
            }
        }
        bus.pump(timeout_ms);
        if (!bus.connected()) {
            set_unavailable(true);
        }
    }

    void run() {
        while (!stop.load()) {
            step(kParkMs);
            if (!bus.connected()) {
                // Nothing left to read; `post` now refuses, so only the destructor wakes us.
                std::unique_lock lock(mutex);
                stopped.wait(lock, [this] { return stop.load(); });
            }
        }
    }
};

FreedesktopNotificationBackend::FreedesktopNotificationBackend(FreedesktopNotificationConfig config)
    : impl_(std::make_unique<Impl>(std::move(config))) {
    if (impl_->config.start_worker && impl_->transport != nullptr) {
        impl_->worker = std::thread([impl = impl_.get()] { impl->run(); });
    }
}

FreedesktopNotificationBackend::~FreedesktopNotificationBackend() {
    if (impl_->worker.joinable()) {
        {
            const std::lock_guard lock(impl_->mutex);
            impl_->stop.store(true);
        }
        impl_->stopped.notify_all();
        impl_->transport->interrupt();
        impl_->worker.join();
    }
}

NotificationBackendCapabilities FreedesktopNotificationBackend::capabilities() const {
    NotificationBackendCapabilities capabilities;
    capabilities.scheduling = false;
    capabilities.badge = false;
    capabilities.push = false;
    return capabilities;
}

bool FreedesktopNotificationBackend::post(const NotificationRequest& request) {
    if (request.deliver_at_ms != 0) {
        return false;
    }
    const std::lock_guard lock(impl_->mutex);
    if (impl_->unavailable || impl_->jobs.size() >= impl_->config.max_queued) {
        return false;
    }
    Tracked record{request.id, request.link, {}};
    for (const NotificationAction& action : request.actions) {
        record.actions.push_back(action.id);
    }
    std::erase_if(impl_->tracked, [&](const Tracked& t) { return t.id == request.id; });
    if (!impl_->tracked.empty() && impl_->tracked.size() >= impl_->config.max_tracked) {
        impl_->tracked.erase(impl_->tracked.begin());
    }
    impl_->tracked.push_back(std::move(record));
    impl_->enqueue({Job::Kind::Post, request});
    return true;
}

bool FreedesktopNotificationBackend::cancel(std::string_view id) {
    const std::lock_guard lock(impl_->mutex);
    if (std::erase_if(impl_->tracked, [id](const Tracked& t) { return t.id == id; }) == 0) {
        return false;
    }
    std::erase_if(impl_->jobs, [id](const Job& job) { return job.request.id == id; });
    Job job{Job::Kind::Close, {}};
    job.request.id = std::string(id);
    impl_->enqueue(std::move(job));
    return true;
}

void FreedesktopNotificationBackend::cancel_all() {
    const std::lock_guard lock(impl_->mutex);
    impl_->tracked.clear();
    impl_->jobs.clear();
    impl_->activations.clear();
    impl_->enqueue({Job::Kind::CloseAll, {}});
}

bool FreedesktopNotificationBackend::set_badge(std::uint32_t) {
    return false;
}

std::size_t
FreedesktopNotificationBackend::drain(const std::function<void(NotificationActivation)>& sink) {
    std::deque<NotificationActivation> taps;
    {
        const std::lock_guard lock(impl_->mutex);
        taps.swap(impl_->activations);
    }
    // Delivered unlocked: a sink may post or cancel.
    for (NotificationActivation& activation : taps) {
        sink(std::move(activation));
    }
    return taps.size();
}

void FreedesktopNotificationBackend::step(int timeout_ms) {
    if (!impl_->config.start_worker) {
        impl_->step(timeout_ms);
    }
}

std::size_t FreedesktopNotificationBackend::failed_posts() const {
    const std::lock_guard lock(impl_->mutex);
    return impl_->failed;
}

} // namespace tessera::appfw
