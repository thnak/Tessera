// SPDX-License-Identifier: MIT

#include "property_syntax.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/var/property_registration.hpp"

#include <string>
#include <string_view>
#include <utility>

namespace tessera::ui::style {

using tessera::detail::lower;
using tessera::detail::trim;
namespace {

bool unquote(std::string_view text, std::string& out) {
    text = trim(text);
    if (text.size() < 2 || (text.front() != '"' && text.front() != '\'') ||
        text.back() != text.front()) {
        return false;
    }
    out = std::string(trim(text.substr(1, text.size() - 2)));
    return true;
}

} // namespace

PropertyRegistrationResult parse_property_registration(const AtRule& at_rule) {
    PropertyRegistrationResult result;
    const auto fail = [&](std::string message) {
        result.ok = false;
        result.error = std::move(message);
        return result;
    };
    PropertyRegistration& registration = result.registration;
    registration.offset = at_rule.offset;

    const std::string_view name = trim(at_rule.prelude);
    if (name.size() < 3 || name.substr(0, 2) != "--" || !detail::is_css_ident(name)) {
        return fail("@property needs one custom property name (--name)");
    }
    registration.name = std::string(name);
    if (!at_rule.has_block) {
        return fail("@property needs a block with syntax, inherits and initial-value");
    }

    // The block is a declaration list; the rule parser reads it through a dummy selector.
    const StyleSheet nested = parse_stylesheet("x{" + at_rule.block + "}");
    bool have_syntax = false;
    bool have_inherits = false;
    for (const Rule& rule : nested.rules) {
        for (const Declaration& declaration : rule.declarations) {
            const std::string descriptor = lower(declaration.property);
            if (descriptor == "syntax") {
                if (!unquote(declaration.value, registration.syntax)) {
                    return fail("@property syntax must be a quoted string");
                }
                have_syntax = true;
            } else if (descriptor == "inherits") {
                const std::string value = lower(trim(declaration.value));
                if (value != "true" && value != "false") {
                    return fail("@property inherits must be true or false");
                }
                registration.inherits = value == "true";
                have_inherits = true;
            } else if (descriptor == "initial-value") {
                registration.initial_value = std::string(trim(declaration.value));
                registration.has_initial_value = true;
            }
        }
    }
    if (!have_syntax) {
        return fail("@property is missing the syntax descriptor");
    }
    if (!have_inherits) {
        return fail("@property is missing the inherits descriptor");
    }

    registration.universal = registration.syntax == "*";
    if (registration.universal) {
        // `initial-value` is optional for the universal syntax; with none the registered property
        // starts as the guaranteed-invalid value, exactly as an unregistered one does.
        result.ok = true;
        return result;
    }
    detail::PropertySyntax syntax;
    if (!detail::parse_property_syntax(registration.syntax, syntax)) {
        return fail("@property syntax `" + registration.syntax + "` is not a valid syntax string");
    }
    if (!registration.has_initial_value) {
        return fail("@property with a typed syntax needs an initial-value");
    }
    if (!detail::property_value_matches(syntax, registration.initial_value)) {
        return fail("@property initial-value `" + registration.initial_value +
                    "` does not match syntax `" + registration.syntax + "`");
    }
    result.ok = true;
    return result;
}

} // namespace tessera::ui::style
