// SPDX-License-Identifier: MIT

// The access generated code makes to a nullable value inside a guard (issue #1533, the TSX
// narrowing of `user && user.name`). The compiler emits it only where a condition proves the value
// present. A binding can still run once between the change that empties the value and the update
// that removes the guarded nodes, so the access is total: an empty optional reads as the zero value
// of its type and is never dereferenced.

#pragma once

#include <optional>

namespace tessera::ui {

template<class T> [[nodiscard]] const T& present(const std::optional<T>& value) noexcept {
    static const T zero{};
    return value.has_value() ? *value : zero;
}

// A temporary would not outlive the reference; generated code only reads lvalues.
template<class T> const T& present(const std::optional<T>&& value) = delete;

} // namespace tessera::ui
