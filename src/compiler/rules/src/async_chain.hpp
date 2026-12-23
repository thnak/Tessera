// SPDX-License-Identifier: MIT

#pragma once

#include "reporter.hpp"

#include <cstddef>
#include <string>

// The chain checker (async_chain.cpp) and the small predicates the async handler analysis shares
// with it.
namespace tessera::compiler::rules::arrow_detail {

// The manifest method of `svc.method(...)` when it names a service binding, else null.
[[nodiscard]] const services::ManifestMethod* service_method(const Context& ctx,
                                                             const jsx::Expr& call);
[[nodiscard]] inline bool is_void(const std::string& type) {
    return type.empty() || type == "void";
}
// The receiver of a `.then`/`.catch`/`.finally` call, or null.
[[nodiscard]] const jsx::Expr* chain_link_receiver(const jsx::Expr& expr);
// Reports every problem of the chain `statement`; returns its step count.
std::size_t check_chain(Context& ctx, const jsx::Expr& statement, bool in_try_catch);

} // namespace tessera::compiler::rules::arrow_detail
