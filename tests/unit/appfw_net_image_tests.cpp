// SPDX-License-Identifier: MIT
//
// NetImageLoader over FakeNet, memory only (#1300): 200, dedup, 404, timeout, an oversized body, a
// wrong signature, a dimension over the limit, offline without a cache, cancellation when the last
// lease goes, memory hits and the memory bound, privacy (no cookie, redacted diagnostics).

#include "appfw_net_image_test_support.hpp"

#include <string>

namespace net_image_test {
namespace {

void ok_200_is_fetched_off_the_ui_thread_and_delivered() {
    Harness h;
    h.fake.push_response(png_response("\"v1\""));
    CountingWaiter waiter;
    const std::uint64_t lease = h.loader.acquire(kUrl, &waiter);
    expect(lease != 0, "an https URL gets a lease");
    expect(h.loader.view(lease).state == State::pending && h.fake.received().empty(),
           "acquire returns at once: nothing ran on the calling thread");
    (void)h.pump();
    const auto view = h.loader.view(lease);
    expect(view.state == State::ready && body_of(view) == remote_image_test::tiny_png_string(),
           "the 200 body is the lease's bytes");
    expect(waiter.changes == 1, "the waiter is told once");
    expect(h.fake.received().size() == 1, "one request");
    if (!h.fake.received().empty()) {
        const auto& sent = h.fake.received().front();
        expect(!appfw::has_header(sent.headers, "Cookie") &&
                   !appfw::has_header(sent.headers, "Authorization"),
               "no cookie and no credentials are sent");
        expect(appfw::has_header(sent.headers, "Accept"), "the request names the image formats");
        expect(sent.max_response_bytes == h.loader.config().max_response_bytes,
               "the body cap travels with the request");
    }
    h.loader.release(lease);
}

void concurrent_requests_share_one_fetch() {
    Harness h;
    h.fake.push_response(png_response(), 10);
    CountingWaiter a;
    CountingWaiter b;
    const auto first = h.loader.acquire(kUrl, &a);
    const auto second = h.loader.acquire(kUrl, &b);
    (void)h.pump(); // the attempt starts on the executor; its delay runs from there
    h.advance(0.02);
    expect(h.fake.received().size() == 1, "dedup: one fetch for two holders");
    expect(a.changes == 1 && b.changes == 1, "both holders are told");
    expect(h.loader.stats().dedup_joins == 1, "the join is counted");
    expect(h.loader.view(second).state == State::ready, "the second holder sees the bytes");
    h.loader.release(first);
    h.loader.release(second);
}

void a_404_fails_with_a_redacted_diagnostic() {
    Harness h;
    h.fake.push_response(status_response(404));
    CountingWaiter waiter;
    const auto lease = h.loader.acquire(kUrl, &waiter);
    (void)h.pump();
    const auto view = h.loader.view(lease);
    expect(view.state == State::failed && view.failure == Failure::http_status, "404 fails");
    const auto diagnostics = h.loader.diagnostics();
    expect(diagnostics.size() == 1 && diagnostics[0].url.find("secret") == std::string::npos,
           "the logged URL goes through redacted_url");
    h.loader.release(lease);
}

void a_timeout_fails_on_the_manual_clock() {
    appfw::NetImageLoaderConfig config;
    config.timeout_ms = 1000;
    Harness h(config);
    h.fake.push_response(png_response(), 5000);
    CountingWaiter waiter;
    const auto lease = h.loader.acquire(kUrl, &waiter);
    h.advance(0.5);
    expect(h.loader.view(lease).state == State::pending, "still pending before the deadline");
    h.advance(1.0);
    expect(h.loader.view(lease).failure == Failure::timeout, "the deadline fails it as timeout");
    h.loader.release(lease);
}

void an_oversized_body_is_refused_before_decode() {
    appfw::NetImageLoaderConfig config;
    config.max_response_bytes = 32;
    Harness h(config);
    h.fake.push_response(png_response());
    CountingWaiter waiter;
    const auto lease = h.loader.acquire(kUrl, &waiter);
    (void)h.pump();
    expect(h.loader.view(lease).failure == Failure::too_large, "too_large");
    h.loader.release(lease);
}

void the_signature_decides_the_format() {
    Harness h;
    appfw::NetResponse gif = png_response();
    gif.body = "GIF89a....";
    gif.headers.emplace_back("Content-Type", "image/png");
    h.fake.push_response(gif);
    CountingWaiter waiter;
    const auto lease = h.loader.acquire(kUrl, &waiter);
    (void)h.pump();
    expect(h.loader.view(lease).failure == Failure::bad_format,
           "a GIF labelled image/png is refused by its signature");
    h.loader.release(lease);

    appfw::NetResponse huge = png_response();
    huge.body = remote_image_test::png_header(100000, 8);
    h.fake.push_response(huge);
    const auto big = h.loader.acquire("https://img.example/huge.png", &waiter);
    (void)h.pump();
    expect(h.loader.view(big).failure == Failure::limit,
           "declared dimensions over the limit fail before anything is decoded");
    h.loader.release(big);
}

void offline_without_a_cache_fails_fast() {
    Harness h;
    h.fake.set_offline(true); // the platform reports no connectivity: nothing is scripted
    CountingWaiter waiter;
    const auto lease = h.loader.acquire(kUrl, &waiter);
    (void)h.pump(); // no clock advance: fail fast
    expect(h.loader.view(lease).failure == Failure::offline, "offline, at once");
    h.loader.release(lease);
}

void the_last_release_cancels_the_fetch() {
    Harness h;
    h.fake.push_response(png_response(), 1000);
    CountingWaiter waiter;
    const auto lease = h.loader.acquire(kUrl, &waiter);
    (void)h.pump();
    expect(h.fake.in_flight() == 1, "the fetch is in flight");
    h.loader.release(lease);
    h.advance(2.0);
    expect(h.loader.stats().cancelled == 1, "the cancellation is counted");
    expect(waiter.changes == 0, "a cancelled load never notifies");
    expect(h.loader.stats().records == 0, "nothing is kept for a cancelled miss");
    expect(h.fake.cancelled_attempts() == 1 || h.client.diagnostics().cancelled == 1,
           "the transport saw the cancellation through the token");
}

void memory_hits_and_the_memory_bound() {
    appfw::NetImageLoaderConfig config;
    config.max_memory_bytes = remote_image_test::tiny_png().size(); // room for one unheld image
    Harness h(config);
    h.fake.push_response(png_response());
    h.fake.push_response(png_response());
    CountingWaiter waiter;
    auto lease = h.loader.acquire(kUrl, &waiter);
    (void)h.pump();
    h.loader.release(lease);
    lease = h.loader.acquire(kUrl, &waiter);
    expect(h.loader.view(lease).state == State::ready && h.fake.received().size() == 1,
           "a released image is served from memory");
    expect(h.loader.stats().memory_hits == 1, "the hit is counted");
    h.loader.release(lease);
    const auto other = h.loader.acquire("https://img.example/b.png", &waiter);
    (void)h.pump();
    h.loader.release(other);
    expect(h.loader.stats().memory_evictions == 1 &&
               h.loader.stats().memory_bytes <= config.max_memory_bytes,
           "unheld bytes stay under the memory bound, oldest first");
}

void a_refused_submit_fails_without_a_callback_into_paint() {
    Harness h;
    h.fake.set_available(false); // the client refuses before anything starts
    CountingWaiter waiter;
    const auto lease = h.loader.acquire(kUrl, &waiter);
    expect(h.loader.view(lease).state == State::failed, "the refusal is visible at once");
    expect(waiter.changes == 0, "and no holder is marked from inside acquire (the paint pass)");
    h.loader.release(lease);
}

void rejected_schemes_get_no_lease() {
    Harness h;
    CountingWaiter waiter;
    expect(h.loader.acquire("http://img.example/a.png", &waiter) == 0 &&
               h.loader.acquire("file:///a.png", &waiter) == 0 &&
               h.loader.acquire("data:image/png;base64,AAAA", &waiter) == 0,
           "http, file and data are refused");
    expect(h.fake.received().empty(), "and never sent");
}

} // namespace
} // namespace net_image_test

int main() {
    using namespace net_image_test;
    ok_200_is_fetched_off_the_ui_thread_and_delivered();
    concurrent_requests_share_one_fetch();
    a_404_fails_with_a_redacted_diagnostic();
    a_timeout_fails_on_the_manual_clock();
    an_oversized_body_is_refused_before_decode();
    the_signature_decides_the_format();
    offline_without_a_cache_fails_fast();
    the_last_release_cancels_the_fetch();
    memory_hits_and_the_memory_bound();
    a_refused_submit_fails_without_a_callback_into_paint();
    rejected_schemes_get_no_lease();
    return g_failures == 0 ? 0 : 1;
}
