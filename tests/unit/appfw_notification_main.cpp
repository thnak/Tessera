// SPDX-License-Identifier: MIT
//
// The driver of the notification contract suite (issue #452, docs/specs/notifications-v1.md
// section 10). The cases live in two TUs - local notifications and activation in
// `appfw_notification_tests.cpp`; push token registration, payload delivery and normalized push
// events in `appfw_notification_push_tests.cpp` - and this one runs both, so the suite is one
// executable and one exit code.
//
// The order is the spec's, and it is deliberate: the local rules are the base every push payload
// reuses, so a failure there is reported first.

#include "appfw_notification_support.hpp"
#include "tessera/testing/err_stream.hpp"

namespace notif_test {
// Defined in `appfw_notification_tests.cpp` and `appfw_notification_push_tests.cpp`.
void run_local_cases();
void run_push_cases();
} // namespace notif_test

int main() {
    notif_test::run_local_cases();
    notif_test::run_push_cases();

    if (notif_test::failures != 0) {
        tessera::testing::err() << "notification: " << notif_test::failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "notification: ok\n";
    return 0;
}
