// SPDX-License-Identifier: MIT

#pragma once

// The fixtures of the `TESSERA_JSX_ASYNC_*` codes of ADR-124 (promise chains and async handlers),
// kept beside jsx_diagnostics_cases.hpp, which is at its line limit. The registry test merges both
// tables. Every one runs against the services manifest the `kServices` entry supplies: `Navigator`
// with a `push` and a `back` (sync) and `load` (async, no result).

#include "jsx_diagnostics_cases.hpp"

namespace jsx_registry {

inline const std::vector<Case> kAsyncCases = {
    // ASYNC_UNHANDLED: a chain whose failing step has no `.catch` (span: the chain). ASYNC_CHAIN: a
    // second `.catch` (span: the chain up to it). ASYNC_DEPTH: nine steps (span: the chain).
    // ASYNC_TYPE: `r` after a step that returns no value (span: the arrow).
    fixture("TESSERA_JSX_ASYNC_UNHANDLED", "async-unhandled", Entry::kServices,
            "function A() {\n"
            "  const nav = useService<Navigator>();\n"
            "  return <View onClick={() => nav.load().then(() => nav.back())}/>;\n"
            "}\n",
            84, 33, 3),
    fixture("TESSERA_JSX_ASYNC_CHAIN", "async-chain", Entry::kServices,
            "function A() {\n"
            "  const nav = useService<Navigator>();\n"
            "  return <View onClick={() => nav.load().catch(() => nav.back()).catch(() => "
            "nav.back())}/>;\n"
            "}\n",
            84, 58, 3),
    fixture(
        "TESSERA_JSX_ASYNC_DEPTH", "async-depth", Entry::kServices,
        "function A() {\n"
        "  const nav = useService<Navigator>();\n"
        "  return <View onClick={() => nav.load().then(() => nav.back()).then(() => "
        "nav.back()).then(() => nav.back()).then(() => nav.back()).then(() => nav.back()).then(() "
        "=> nav.back()).then(() => nav.back()).then(() => nav.back()).catch(() => nav.back())}/>;\n"
        "}\n",
        84, 218, 3),
    // FETCH_FORM: `json()` without its type (span: the `r.json()` call).
    fixture("TESSERA_JSX_FETCH_FORM", "fetch-form", Entry::kServices,
            "function A() {\n"
            "  const nav = useService<Navigator>();\n"
            "  return <View onClick={() => fetch(\"https://a\").then(r => r.json()).catch(() => "
            "nav.back())}/>;\n"
            "}\n",
            113, 8, 3),
    // ASYNC_JOIN: a `Promise.all` over one call (span: the `Promise.all(...)` call).
    fixture("TESSERA_JSX_ASYNC_JOIN", "async-join", Entry::kServices,
            "function A() {\n"
            "  const nav = useService<Navigator>();\n"
            "  return <View onClick={async () => { try { await Promise.all([nav.load()]); } "
            "catch (e) { nav.back(); } }}/>;\n"
            "}\n",
            104, 25, 3),
    fixture("TESSERA_JSX_ASYNC_TYPE", "async-type", Entry::kServices,
            "function A() {\n"
            "  const nav = useService<Navigator>();\n"
            "  return <View onClick={() => nav.load().then(r => nav.back()).catch(() => "
            "nav.back())}/>;\n"
            "}\n",
            100, 15, 3),
};

} // namespace jsx_registry
