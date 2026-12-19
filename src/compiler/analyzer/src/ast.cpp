// SPDX-License-Identifier: MIT

// The out-of-line destructors of the recursive AST nodes (issue #1893). Each was previously an
// implicit inline destructor emitted as a weak definition in every translation unit that owned a
// node; one definition here removes that code generation from ~100 units while leaving the tree
// destruction unchanged (copy and move remain defaulted in the header).
#include "tessera/compiler/jsx/ast.hpp"
#include "tessera/compiler/jsx/type_ast.hpp"

namespace tessera::compiler::jsx {

Expr::~Expr() = default;
JsxNode::~JsxNode() = default;
TypeNode::~TypeNode() = default;

} // namespace tessera::compiler::jsx
