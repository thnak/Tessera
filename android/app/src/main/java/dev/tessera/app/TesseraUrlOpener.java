// SPDX-License-Identifier: MIT

package dev.tessera.app;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;

import java.lang.ref.WeakReference;

/**
 * Hands a URL to the platform's handler as an {@code ACTION_VIEW} intent (issue #1129).
 *
 * <p>The engine's shell back end ({@code src/platform/android/shell_android.hpp}) calls
 * {@link #open} from an I/O worker through JNI. {@code startActivity} is a binder call that is
 * legal off the main thread, so the worker never has to hop to the UI thread and wait for it. The
 * engine has already applied the scheme floor ({@code check_open_url}) before the string gets here.
 *
 * <p>{@code CATEGORY_BROWSABLE} limits the match to handlers that declared they accept links from
 * outside, so a URL can never start an app's non-browsable exported activity. No package-visibility
 * {@code <queries>} entry is needed: Android 11 restricts {@code resolveActivity}, not
 * {@code startActivity}, and this does not pre-query.
 */
final class TesseraUrlOpener {
    private static WeakReference<Context> context = new WeakReference<>(null);

    private TesseraUrlOpener() {}

    /** Caches the class and method handle for the native launcher (see open_url_bridge.cpp). */
    private static native void nativeInit();

    /** Installs the context the intent starts from; the view calls this when it is created. */
    static synchronized void attach(Context newContext) {
        context = new WeakReference<>(newContext);
        nativeInit();
    }

    /** True when the platform accepted the intent, false for no handler or no live context. */
    static boolean open(String url) {
        final Context current;
        synchronized (TesseraUrlOpener.class) {
            current = context.get();
        }
        if (current == null || url == null) {
            return false;
        }
        try {
            final Intent intent = new Intent(Intent.ACTION_VIEW, Uri.parse(url));
            intent.addCategory(Intent.CATEGORY_BROWSABLE);
            if (!(current instanceof Activity)) {
                intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
            }
            current.startActivity(intent);
            return true;
        } catch (ActivityNotFoundException | SecurityException e) {
            return false;
        }
    }
}
