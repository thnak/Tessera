// SPDX-License-Identifier: MIT
//
// The JNI launcher for the Android shell back end's `OpenUrl` (issue #1129). The back end is pure
// C++ (src/platform/android/shell_android.hpp); this file is the only place the intent is built, by
// calling `TesseraUrlOpener.open(String)` from the I/O worker that runs the launcher.
//
// Not exercised by the host lanes: it needs an NDK build, and the intent itself needs a device or
// an emulator. The back end around it is covered by `appfw_shell_android`.

#include "android_clipboard_text.hpp"
#include "open_url_bridge.hpp"

#include <jni.h>
#include <mutex>
#include <string>

namespace tessera::android_shell {
namespace {

std::mutex g_mutex;
JavaVM* g_vm = nullptr;
jclass g_opener_class = nullptr; // global ref: a worker thread cannot FindClass the app's class
jmethodID g_open_method = nullptr;

// Attaches the calling worker for the duration of one call and detaches only what it attached.
class ScopedEnv {
public:
    explicit ScopedEnv(JavaVM* vm)
        : vm_(vm) {
        if (vm_ == nullptr) {
            return;
        }
        if (vm_->GetEnv(reinterpret_cast<void**>(&env_), JNI_VERSION_1_6) == JNI_OK) {
            return;
        }
        if (vm_->AttachCurrentThread(&env_, nullptr) == JNI_OK) {
            attached_ = true;
        } else {
            env_ = nullptr;
        }
    }
    ~ScopedEnv() {
        if (attached_) {
            vm_->DetachCurrentThread();
        }
    }
    ScopedEnv(const ScopedEnv&) = delete;
    ScopedEnv& operator=(const ScopedEnv&) = delete;

    [[nodiscard]] JNIEnv* get() const noexcept {
        return env_;
    }

private:
    JavaVM* vm_ = nullptr;
    JNIEnv* env_ = nullptr;
    bool attached_ = false;
};

} // namespace

bool android_open_url(const std::string& url) {
    JavaVM* vm = nullptr;
    jclass opener = nullptr;
    jmethodID method = nullptr;
    {
        const std::lock_guard lock(g_mutex);
        vm = g_vm;
        opener = g_opener_class;
        method = g_open_method;
    }
    if (vm == nullptr || opener == nullptr || method == nullptr) {
        return false;
    }
    const ScopedEnv scoped(vm);
    JNIEnv* env = scoped.get();
    if (env == nullptr) {
        return false;
    }
    // NewStringUTF wants modified UTF-8, which spells a supplementary-plane character differently;
    // UTF-16 is what the VM wants, and the shared converter is already unit-tested.
    const std::u16string units = tessera::hal::android::utf8_to_utf16(url);
    jstring jurl = env->NewString(reinterpret_cast<const jchar*>(units.data()),
                                  static_cast<jsize>(units.size()));
    if (jurl == nullptr) {
        env->ExceptionClear();
        return false;
    }
    const jboolean opened = env->CallStaticBooleanMethod(opener, method, jurl);
    env->DeleteLocalRef(jurl);
    if (env->ExceptionCheck() == JNI_TRUE) {
        env->ExceptionClear(); // never let a Java exception cross into the worker's C++ frames
        return false;
    }
    return opened == JNI_TRUE;
}

} // namespace tessera::android_shell

extern "C" JNIEXPORT void JNICALL Java_dev_tessera_app_TesseraUrlOpener_nativeInit(JNIEnv* env,
                                                                                   jclass opener) {
    const std::lock_guard lock(tessera::android_shell::g_mutex);
    if (tessera::android_shell::g_opener_class != nullptr) {
        return; // attach runs on every view creation; the handles never change
    }
    env->GetJavaVM(&tessera::android_shell::g_vm);
    tessera::android_shell::g_open_method =
        env->GetStaticMethodID(opener, "open", "(Ljava/lang/String;)Z");
    if (tessera::android_shell::g_open_method == nullptr) {
        env->ExceptionClear();
        return;
    }
    tessera::android_shell::g_opener_class = static_cast<jclass>(env->NewGlobalRef(opener));
}
