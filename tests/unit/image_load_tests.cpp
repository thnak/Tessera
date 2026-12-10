// SPDX-License-Identifier: MIT
//
// ImageLoadTracker (#1358): one onLoad/onError per resolved selection, a changed selection restarts
// the chain, and repeated paint reports do not re-fire.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/image_load.hpp"
#include "tessera/ui/paint/image_source.hpp"

#include <cstddef>
#include <vector>

namespace {

using tessera::ui::paint::ImageLoadOutcome;
using tessera::ui::paint::ImageLoadReport;
using tessera::ui::paint::ImageLoadTracker;
using tessera::ui::paint::ImageSourceCandidate;

bool expect(bool ok, const char* what) {
    if (!ok) {
        tessera::testing::err() << "FAILED: " << what << "\n";
    }
    return ok;
}

} // namespace

int main() {
    ImageLoadTracker tracker;
    std::vector<std::size_t> loads;
    int errors = 0;
    tracker.set_handlers([&loads](std::size_t i) { loads.push_back(i); }, [&errors] { ++errors; });

    const ImageSourceCandidate a[] = {{"a.png", 1.0f, 0, "", true}, {"b.png", 1.0f, 0, "", true}};
    const ImageSourceCandidate b[] = {{"a.png", 1.0f, 0, "", true}, {"c.png", 1.0f, 0, "", true}};
    const auto key_a = tessera::ui::paint::image_selection_key(a, 2, "a.png");
    const auto key_b = tessera::ui::paint::image_selection_key(b, 2, "a.png");
    bool ok = expect(key_a != key_b, "different chains have different selection keys");

    for (int i = 0; i < 3; ++i) {
        tracker.on_image_load(ImageLoadReport{ImageLoadOutcome::loaded, 1, key_a});
    }
    ok &= expect(loads.size() == 1 && loads[0] == 1 && errors == 0,
                 "repeated reports fire one onLoad with the winning index");

    tracker.on_image_load(ImageLoadReport{ImageLoadOutcome::exhausted, 0, key_b});
    tracker.on_image_load(ImageLoadReport{ImageLoadOutcome::exhausted, 0, key_b});
    ok &= expect(errors == 1 && loads.size() == 1, "an exhausted chain fires one onError");

    tracker.on_image_load(ImageLoadReport{ImageLoadOutcome::loaded, 0, key_a});
    ok &=
        expect(loads.size() == 2 && loads[1] == 0, "a re-selected chain restarts and fires again");
    ok &= expect(tracker.load_count() == 2 && tracker.error_count() == 1, "counters match");
    return ok ? 0 : 1;
}
