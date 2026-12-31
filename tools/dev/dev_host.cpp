// SPDX-License-Identifier: MIT

#include "dev_host.hpp"
#include "tessera/appfw/router_service.hpp"
#include "tessera/appfw/state_storage.hpp"
#include "tessera/appfw/storage.hpp"
#include "tessera/hal/filesystem.hpp"
#include "tessera/runtime/manual_io_executor.hpp"

#include <charconv>

namespace tessera::dev {
namespace {

namespace fs = std::filesystem;

constexpr std::size_t kMaxDiagnostics = 256;

bool is_router(const ir::Service& service) {
    return service.type.ends_with("RouterService");
}

std::string service_name(const ir::Service& service) {
    const std::size_t colons = service.type.rfind("::");
    return colons == std::string::npos ? service.type : service.type.substr(colons + 2);
}

std::string text_of(const std::vector<eval::Value>& args, std::size_t index) {
    if (index >= args.size()) {
        return {};
    }
    const std::string* text = args[index].as_string();
    return text != nullptr ? *text : std::string();
}

} // namespace

void DevDiagnostics::add(std::string severity, std::string code, std::string message) {
    if (entries_.size() >= kMaxDiagnostics || !seen_.insert(code + "\n" + message).second) {
        return;
    }
    entries_.push_back({std::move(severity), std::move(code), std::move(message)});
}

// The runtime's storage stack, run to completion on this thread after every operation: a design
// tool has no frame to protect.
struct DevStorage::Disk {
    std::unique_ptr<tessera::hal::FileSystem> files = tessera::hal::create_native_file_system();
    tessera::runtime::ManualIoExecutor executor;
    std::unique_ptr<appfw::Storage> storage;
    std::unique_ptr<appfw::StateStorage> state;
    std::map<std::string, appfw::StateStorage::Handle, std::less<>> handles;

    void drain() {
        while (executor.run_one() || executor.run_completion_one()) {
        }
    }
    static void ignore(void*, std::string_view) {}
    appfw::StateStorage::Handle handle(std::string_view key) {
        if (const auto found = handles.find(key); found != handles.end()) {
            return found->second;
        }
        const appfw::StateStorage::Handle made = state->subscribe(key, &Disk::ignore, nullptr);
        handles.emplace(std::string(key), made);
        drain();
        return made;
    }
    void open(const fs::path& directory) {
        handles.clear();
        state.reset();
        appfw::StorageConfig config;
        config.root = directory.generic_string();
        storage = std::make_unique<appfw::Storage>(std::move(config), executor, *files);
        state = std::make_unique<appfw::StateStorage>(*storage);
    }
};

DevStorage::DevStorage() = default;
DevStorage::~DevStorage() = default;

bool DevStorage::open(const fs::path& directory) {
    std::error_code error;
    fs::create_directories(directory, error);
    if (error) {
        return false;
    }
    directory_ = directory;
    disk_ = std::make_unique<Disk>();
    disk_->open(directory_);
    return true;
}

bool DevStorage::persistent() const noexcept {
    return disk_ != nullptr;
}

std::optional<std::string> DevStorage::load(std::string_view key) {
    if (disk_ == nullptr) {
        const auto found = memory_.find(std::string(key));
        return found == memory_.end() ? std::nullopt : std::optional<std::string>(found->second);
    }
    const appfw::StateStorage::Handle handle = disk_->handle(key);
    if (handle == 0) {
        return std::nullopt;
    }
    keys_.emplace(key);
    const auto cached = disk_->state->cached(handle);
    return cached ? std::optional<std::string>(std::string(*cached)) : std::nullopt;
}

void DevStorage::save(std::string_view key, std::string text) {
    keys_.emplace(key);
    if (disk_ == nullptr) {
        memory_[std::string(key)] = std::move(text);
        return;
    }
    if (const appfw::StateStorage::Handle handle = disk_->handle(key); handle != 0) {
        disk_->state->write(handle, std::move(text));
        disk_->drain();
    }
}

void DevStorage::clear() {
    keys_.clear();
    memory_.clear();
    if (disk_ == nullptr) {
        return;
    }
    // Only the entries `StateStorage` names (`state.<key>`) are removed.
    std::error_code error;
    std::vector<fs::path> entries;
    for (fs::directory_iterator it(directory_, error), end; !error && it != end;
         it.increment(error)) {
        if (it->path().filename().generic_string().starts_with("state.")) {
            entries.push_back(it->path());
        }
    }
    for (const fs::path& entry : entries) {
        fs::remove(entry, error);
    }
    disk_->open(directory_);
}

std::map<std::string, std::string> DevStorage::entries() {
    std::map<std::string, std::string> out;
    for (const std::string& key : std::set<std::string>(keys_)) {
        if (auto text = load(key)) {
            out.emplace(key, std::move(*text));
        }
    }
    return out;
}

std::optional<eval::Value> DevHost::observe(const ir::Service& service,
                                            const ir::Observable& observable) {
    if (!is_router(service)) {
        std::optional<eval::Value> real;
        if (services_ != nullptr) {
            real = services_->observe(service, observable);
        }
        if (auto value = mocks_.observe(service, observable, real)) {
            return value;
        }
        if (real) {
            return real;
        }
        if (services_ == nullptr && observable.member == "state") {
            return std::nullopt; // a store reads its declared initial state
        }
        if (service.type.ends_with("LocaleService")) {
            return std::nullopt; // `useTranslation`: the session shows the default locale
        }
        diagnostics_.add("info", "TESSERA_DEV_SERVICE_DEFAULT",
                         "`" + service_name(service) + "." + observable.member +
                             "` is developer C++ the interpreter does not run; it reads the "
                             "default value");
        return std::nullopt;
    }
    const std::string& member = observable.member;
    if (member == "pattern") {
        std::string pattern = router_.pattern();
        if (pattern.empty() || (pattern == "/not-found" && router_.pathname() != pattern)) {
            diagnostics_.add("warning", "TESSERA_DEV_ROUTE_UNKNOWN",
                             "no `<Route path>` matches `" + router_.pathname() + "`");
        }
        return eval::Value::of_string(std::move(pattern));
    }
    if (member == "pathname") {
        return eval::Value::of_string(router_.pathname());
    }
    if (member == "param") {
        return eval::Value::of_string(router_.param(observable.key));
    }
    if (member == "query") {
        return eval::Value::of_string(router_.query(observable.key));
    }
    if (member == "query_int") {
        const std::string text = router_.query(observable.key);
        std::int32_t value = 0;
        const auto read = std::from_chars(text.data(), text.data() + text.size(), value);
        return eval::Value::of_int(read.ec == std::errc{} ? value : 0);
    }
    if (member == "block_state") {
        return eval::Value::of_string("unblocked");
    }
    return std::nullopt;
}

bool DevHost::call(const ir::Service& service, std::string_view method,
                   const std::vector<eval::Value>& args) {
    if (!is_router(service)) {
        if (const auto mocked = mocks_.call(service, method, args)) {
            if (!mocked->empty()) {
                diagnostics_.add(
                    "warning", "TESSERA_DEV_SERVICE_ERROR",
                    "`" + service_name(service) + "." + std::string(method) + "` failed: " +
                        (mocks_.holds_secret(*mocked) ? std::string("<secret>") : *mocked));
            }
            return true;
        }
        if (const auto reply = request(service, method, args)) {
            return true; // the observables it moved are read again
        }
        diagnostics_.add("info", "TESSERA_DEV_CALL_IGNORED",
                         "call `" + service_name(service) + "." + std::string(method) +
                             "` is developer C++ the interpreter does not run; nothing happened");
        return false;
    }
    (void)mocks_.withhold(service, method, args, mock::Json::array()); // a secret in a URL
    if (services_ != nullptr && services_->router() != nullptr) {
        return forward_route(*services_->router(), method, args);
    }
    if (method == "push") {
        router_.push(text_of(args, 0));
    } else if (method == "replace") {
        router_.replace(text_of(args, 0));
    } else if (method == "back") {
        if (!router_.back()) {
            return false;
        }
    } else if (method == "forward") {
        if (!router_.forward()) {
            return false;
        }
    } else {
        diagnostics_.add("info", "TESSERA_DEV_CALL_IGNORED",
                         "`RouterService." + std::string(method) +
                             "` is not modelled by the dev session");
        return false;
    }
    route_changed_ = true;
    return true;
}

std::optional<cli::PreviewServiceReply> DevHost::request(const ir::Service& service,
                                                         std::string_view method,
                                                         const std::vector<eval::Value>& args) {
    auto reply = mocks_.request(service, method, args);
    if (!reply && services_ != nullptr) {
        reply = services_->request(service, method, args);
    }
    if (reply && reply->pending == 0 && !reply->value) {
        diagnostics_.add("warning", "TESSERA_DEV_SERVICE_ERROR",
                         "`" + service_name(service) + "." + std::string(method) + "` failed: " +
                             (mocks_.holds_secret(reply->value.error()) ? std::string("<secret>")
                                                                        : reply->value.error()));
    }
    return reply;
}

bool DevHost::native(std::string_view component, std::string_view binding,
                     const std::vector<eval::Value>& args) {
    std::string value;
    if (!args.empty()) {
        if (const eval::Record* record = args.front().as_record()) {
            if (const eval::Value* field = record->find("value")) {
                if (const std::string* text = field->as_string()) {
                    value = *text;
                }
            }
        }
    }
    if (services_ != nullptr && services_->app().native({component, binding, value})) {
        return true;
    }
    diagnostics_.add("warning", "TESSERA_DEV_UNRUN",
                     "`bind::" + std::string(binding) + "` of `" + std::string(component) +
                         "` is developer C++; answer it in `App::native`");
    return false;
}

bool DevHost::forward_route(appfw::RouterService& router, std::string_view method,
                            const std::vector<eval::Value>& args) {
    const auto at = [&args](std::size_t index) { return text_of(args, index); };
    if (method == "push") {
        router.push(at(0));
    } else if (method == "replace") {
        router.replace(at(0));
    } else if (method == "back") {
        router.back();
    } else if (method == "forward") {
        router.forward();
    } else if (method == "proceed") {
        router.proceed();
    } else if (method == "reset_block") {
        router.reset_block();
    } else if (method == "set_query") {
        router.set_query(at(0), at(1));
    } else if (method == "set_query2") {
        router.set_query2(at(0), at(1), at(2), at(3));
    } else {
        diagnostics_.add("info", "TESSERA_DEV_CALL_IGNORED",
                         "`RouterService." + std::string(method) +
                             "` is not forwarded by the dev session");
        return false;
    }
    return true;
}

// The runtime's LinkRouter rule: an absolute path is a push, anything else leaves the app.
void DevHost::open_link(std::string_view href) {
    if (href.starts_with('/') && !href.starts_with("//")) {
        if (services_ != nullptr && services_->router() != nullptr) {
            services_->router()->push(href);
            return;
        }
        router_.push(href);
        route_changed_ = true;
        return;
    }
    diagnostics_.add("info", "TESSERA_DEV_CALL_IGNORED",
                     "an external link was pressed; the dev session does not open it");
}

void DevHost::degraded(const std::string& message) {
    if (message.starts_with("TESSERA_SCENE_UNSUPPORTED")) {
        diagnostics_.add("warning", "TESSERA_DEV_UNSUPPORTED", message + " (left out)");
        return;
    }
    diagnostics_.add("warning", "TESSERA_DEV_DEGRADED",
                     message + " (the value is left empty; often a service the interpreter does "
                               "not run)");
}

std::optional<std::string> DevHost::stored(std::string_view key) {
    if (!storage_.persistent()) {
        diagnostics_.add("info", "TESSERA_DEV_STORAGE_MEMORY",
                         "`useStorage` values are kept in memory only; pass --persist to store "
                         "them");
    }
    return storage_.load(key);
}

void DevHost::store(std::string_view key, std::string text) {
    storage_.save(key, std::move(text));
}

} // namespace tessera::dev
