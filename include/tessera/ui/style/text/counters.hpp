// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// CSS counters and the `content` function substitution they feed (CSS Lists 3, issue #1005).
// One grammar shared by the registry validator, the generated-content resolver and the tests, so a
// value the stylesheet accepts is one the resolver understands.
namespace tessera::ui::style {

struct CounterValue {
    std::string name;
    std::int32_t value = 0;
    // False when the declaration wrote just the name; the property then applies its own default
    // (0 for reset/set, 1 for increment).
    bool explicit_value = false;
};

// `none` or a whitespace-separated list of `<name> [<integer>]?` pairs. Nullopt when the text is
// not that grammar, so the declaration is rejected rather than silently ignored.
[[nodiscard]] std::optional<std::vector<CounterValue>> parse_counter_values(std::string_view value);

// One instantiated counter in a scope stack. `scope_depth` is the element depth that owns it: the
// counter stays in scope until that depth's parent finishes, which is what makes a reset visible to
// following siblings (CSS Lists 3 counter scope).
struct CounterInstance {
    std::string name;
    std::int32_t value = 0;
    std::size_t scope_depth = 0;
};

// A live counter scope. The resolver walks the scene in document order and calls `apply` once per
// element, then `pop_children` when leaving that element.
class CounterScope {
public:
    // Applies `counter-reset`, then `counter-set`, then `counter-increment` (CSS Lists 3 order).
    // `length` is zero when the value is `none`/empty. Returns the number of instances pushed,
    // which the caller pops when the owning depth ends.
    void apply(std::string_view reset, std::string_view set, std::string_view increment,
               std::size_t depth);

    // Drops every instance a child at `depth + 1` created (their scope ended with that depth).
    void pop_depth(std::size_t depth);
    // Drops every instance created at `depth` too (used when the whole scope ends).
    void pop_scope(std::size_t depth);

    // The innermost value of `name`, or nullopt when no counter of that name is in scope.
    [[nodiscard]] std::optional<std::int32_t> value(std::string_view name) const;
    // Every value of `name` in scope, outermost first (the `counters()` path).
    [[nodiscard]] std::vector<std::int32_t> values(std::string_view name) const;

    [[nodiscard]] const std::vector<CounterInstance>& instances() const noexcept {
        return stack_;
    }

private:
    void reset_value(std::string_view value, std::size_t depth);
    void set_value(std::string_view value, std::size_t depth);
    void increment_value(std::string_view value, std::size_t depth);
    [[nodiscard]] CounterInstance* find(std::string_view name);

    std::vector<CounterInstance> stack_;
};

// The lookup `resolve_content` needs. A resolved snapshot answers for one element.
class CounterLookup {
public:
    virtual ~CounterLookup() = default;
    [[nodiscard]] virtual std::optional<std::int32_t> value(std::string_view name) const = 0;
    [[nodiscard]] virtual std::vector<std::int32_t> values(std::string_view name) const = 0;
};

// A `CounterLookup` over a scope snapshot.
class SnapshotLookup final : public CounterLookup {
public:
    explicit SnapshotLookup(const std::vector<CounterInstance>& instances)
        : instances_(instances) {}
    [[nodiscard]] std::optional<std::int32_t> value(std::string_view name) const override;
    [[nodiscard]] std::vector<std::int32_t> values(std::string_view name) const override;

private:
    const std::vector<CounterInstance>& instances_;
};

// The text of one counter value in a built-in style (`decimal` by default). An unknown style or a
// value the style cannot spell falls back to decimal, exactly like `list_marker_text`.
[[nodiscard]] std::string counter_text(std::int32_t value, std::string_view style);

// Resolves a `content` value to text: quoted strings and `counter(name [, style])` /
// `counters(name, separator [, style])` components, concatenated. `normal` returns nullopt (no
// override); `none` returns an empty string (draw nothing); an unsupported component (`attr()`,
// `url()`, `open-quote`, ...) returns nullopt so the caller keeps its existing behaviour.
[[nodiscard]] std::optional<std::string> resolve_content(std::string_view content,
                                                         const CounterLookup& counters);

// True when `value` is a `content` grammar this module can resolve: `normal`, `none`, or a
// non-empty sequence of strings and counter functions. Used by the registry validator.
[[nodiscard]] bool is_supported_content(std::string_view value);

} // namespace tessera::ui::style
