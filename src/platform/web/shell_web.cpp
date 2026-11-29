// SPDX-License-Identifier: MIT

#include "shell_web.hpp"
#include "tessera/appfw/shell_url.hpp"

#include <memory>
#include <string_view>
#include <utility>

#ifdef __EMSCRIPTEN__
extern "C" int tessera_js_open_url(const char* url);
#endif

namespace tessera::appfw {
namespace {

class WebShellBackend final : public ShellBackend {
public:
    WebShellBackend(runtime::CompletionQueue& completions, WebUrlOpener opener)
        : completions_(&completions),
          opener_(std::move(opener)) {
        if (!opener_) {
#ifdef __EMSCRIPTEN__
            opener_ = [](const std::string& url) { return tessera_js_open_url(url.c_str()) != 0; };
#else
            opener_ = [](const std::string&) { return false; };
#endif
        }
    }

    [[nodiscard]] ShellBackendCapabilities capabilities() const override {
        ShellCapabilities capabilities;
        capabilities.supported = shell_capability_bit(ShellCapability::OpenUrl);
        capabilities.permissioned = capabilities.supported;
        return ShellBackendCapabilities{capabilities};
    }

    [[nodiscard]] std::string_view name() const noexcept override {
        return "web";
    }

    bool start_clipboard_read(runtime::CancellationToken, ClipboardReadCompletion) override {
        return false;
    }
    bool start_clipboard_write(ClipboardContent, runtime::CancellationToken,
                               ClipboardWriteCompletion) override {
        return false;
    }
    bool start_dialog(DialogRequest, runtime::CancellationToken, DialogCompletion) override {
        return false;
    }
    bool start_drop(DropRequest, runtime::CancellationToken, DropCompletion) override {
        return false;
    }

    bool start_open_url(std::string url, runtime::CancellationToken token,
                        OpenUrlCompletion on_done) override {
        if (token.cancelled()) {
            return true;
        }
        const bool ok = check_open_url(url) == UrlRejection::None && opener_(url);
        completions_->post(runtime::CompletionPriority::Visible,
                           [on_done = std::move(on_done), ok]() {
                               if (on_done) {
                                   on_done(ok);
                               }
                           });
        return true;
    }

private:
    runtime::CompletionQueue* completions_ = nullptr;
    WebUrlOpener opener_;
};

} // namespace

std::unique_ptr<ShellBackend> create_web_shell_backend(runtime::CompletionQueue& completions,
                                                       WebUrlOpener opener) {
    return std::make_unique<WebShellBackend>(completions, std::move(opener));
}

} // namespace tessera::appfw
