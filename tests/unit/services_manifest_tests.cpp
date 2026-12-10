// SPDX-License-Identifier: MIT
//
// The `ui/services.json` reader (docs/specs/services-manifest-v1.md, issue #177): a valid file, and
// one case per diagnostic of section 4 so a code cannot drift to another failure.

#include "tessera/testing/err_stream.hpp"
#include "tessera/compiler/services/manifest.hpp"

#include <string>
#include <string_view>

namespace {

namespace svc = tessera::compiler::services;

int failures = 0;

void check(bool condition, std::string_view name) {
    if (!condition) {
        tessera::testing::err() << "FAIL " << name << "\n";
        ++failures;
    }
}

constexpr std::string_view kValid = R"({
  "version": 1,
  "services": [
    {
      "id": "demo.nav",
      "name": "Navigator",
      "cpp": { "type": "demo::Navigator", "header": "demo/navigator.hpp", "note": "ignored" },
      "methods": [
        { "name": "push", "params": [{ "name": "route", "type": "string" }], "returns": "void" },
        { "name": "depth", "params": [], "returns": "int" },
        { "name": "find", "params": [{ "name": "ids", "type": "list<optional<int>>" }],
          "returns": "Route" }
      ]
    },
    {
      "id": "tessera.http",
      "name": "HttpService",
      "cpp": { "type": "tessera::appfw::HttpService", "header": "tessera/appfw/http_service.hpp" },
      "methods": []
    }
  ]
})";

// Parses `text` and returns the error code, or "" when it parsed.
std::string code_of(std::string_view text) {
    const auto parsed = svc::parse_services_manifest(text);
    return parsed ? std::string() : parsed.error().code;
}

std::string with_service(std::string_view service) {
    return std::string(R"({"version":1,"services":[)") + std::string(service) + "]}";
}

// ADR-124 decision 12: `idempotent` defaults to false and must be a boolean.
void idempotent_methods() {
    const auto parsed = svc::parse_services_manifest(with_service(
        R"({"id":"demo.c","name":"Catalog","cpp":{"type":"demo::Catalog","header":"demo/c.hpp"},
            "methods":[{"name":"load","params":[],"returns":"string","async":true,"idempotent":true},
                       {"name":"save","params":[],"returns":"int","async":true},
                       {"name":"pin","params":[],"returns":"int","idempotent":false}]})"));
    check(parsed.has_value(), "a manifest with idempotent flags parses");
    if (!parsed) {
        return;
    }
    const svc::ManifestService* catalog = parsed->find_name("Catalog");
    check(catalog != nullptr && catalog->find_method("load")->idempotent,
          "idempotent: true is read");
    check(catalog != nullptr && !catalog->find_method("save")->idempotent,
          "idempotent defaults to false (non-idempotent)");
    check(catalog != nullptr && !catalog->find_method("pin")->idempotent,
          "idempotent: false is read");
    check(
        code_of(with_service(
            R"({"id":"demo.c","name":"Catalog","cpp":{"type":"demo::Catalog","header":"demo/c.hpp"},
                  "methods":[{"name":"load","params":[],"returns":"string","idempotent":"yes"}]})")) ==
            "TESSERA_SVC_MANIFEST_SYNTAX",
        "a non-boolean idempotent is a syntax error");
}

// Issue #1524: `async` marks a method TSX may only await.
void async_methods() {
    const auto parsed = svc::parse_services_manifest(with_service(
        R"({"id":"demo.c","name":"Catalog","cpp":{"type":"demo::Catalog","header":"demo/c.hpp"},
            "methods":[{"name":"load","params":[],"returns":"string","async":true},
                       {"name":"peek","params":[],"returns":"int"},
                       {"name":"slow","params":[],"returns":"int","async":false}]})"));
    check(parsed.has_value(), "a manifest with async methods parses");
    if (!parsed) {
        return;
    }
    const svc::ManifestService* catalog = parsed->find_name("Catalog");
    check(catalog != nullptr && catalog->find_method("load")->async, "async: true is read");
    check(catalog != nullptr && !catalog->find_method("peek")->async, "async defaults to false");
    check(catalog != nullptr && !catalog->find_method("slow")->async, "async: false is read");
    check(
        code_of(with_service(
            R"({"id":"demo.c","name":"Catalog","cpp":{"type":"demo::Catalog","header":"demo/c.hpp"},
                  "methods":[{"name":"load","params":[],"returns":"string","async":"yes"}]})")) ==
            "TESSERA_SVC_MANIFEST_SYNTAX",
        "a non-boolean async is a syntax error");
}

void a_valid_file_round_trips() {
    const auto parsed = svc::parse_services_manifest(kValid);
    check(parsed.has_value(), "a valid manifest parses");
    if (!parsed) {
        return;
    }
    check(parsed->services.size() == 2, "both services are read, in order");
    const svc::ManifestService* nav = parsed->find_name("Navigator");
    check(nav != nullptr && nav->id == "demo.nav" && nav->cpp_type == "demo::Navigator" &&
              nav->header == "demo/navigator.hpp",
          "the C++ spelling and header are copied");
    check(nav != nullptr && nav->methods.size() == 3, "three methods are read");
    const svc::ManifestMethod* push = nav != nullptr ? nav->find_method("push") : nullptr;
    check(push != nullptr && push->returns == "void" && push->params.size() == 1 &&
              push->params[0].name == "route" && push->params[0].type == "string",
          "a method keeps its params and return in order");
    check(nav != nullptr && nav->find_method("find") != nullptr &&
              nav->find_method("find")->returns == "Route",
          "a record name is accepted by shape");
    check(parsed->find_id("tessera.http") != nullptr, "lookup by id works");
    check(parsed->find_name("Missing") == nullptr, "an unknown name finds nothing");
}

void each_diagnostic_has_its_code() {
    check(code_of("{not json") == "TESSERA_SVC_MANIFEST_SYNTAX", "invalid JSON is syntax");
    check(code_of("[]") == "TESSERA_SVC_MANIFEST_SYNTAX", "a non-object root is syntax");
    check(code_of(R"({"version":1})") == "TESSERA_SVC_MANIFEST_SYNTAX",
          "missing services is syntax");
    check(code_of(R"({"version":2,"services":[]})") == "TESSERA_SVC_MANIFEST_VERSION",
          "a newer version is version, and the file is not partly read");
    check(code_of(R"({"version":"1","services":[]})") == "TESSERA_SVC_MANIFEST_SYNTAX",
          "a string version is syntax");
    check(code_of(R"({"version":1,"services":[],"extra":1})") == "TESSERA_SVC_MANIFEST_UNKNOWN_KEY",
          "an unknown top-level key is unknown_key");
    check(code_of(with_service(R"({"id":"a.b","name":"A","cpp":{"type":"A","header":"a.hpp"},)"
                               R"("methods":[],"oops":1})")) == "TESSERA_SVC_MANIFEST_UNKNOWN_KEY",
          "an unknown service key is unknown_key");
    check(code_of(with_service(R"({"id":"Bad Id","name":"A","cpp":{"type":"A","header":"a.hpp"},)"
                               R"("methods":[]})")) == "TESSERA_SVC_MANIFEST_SYNTAX",
          "an id that is not reverse-DNS is syntax");
    check(code_of(with_service(R"({"id":"a.b","name":"1A","cpp":{"type":"A","header":"a.hpp"},)"
                               R"("methods":[]})")) == "TESSERA_SVC_MANIFEST_SYNTAX",
          "a name that is not an identifier is syntax");
}

void types_and_duplicates() {
    const auto method = [](std::string_view body) {
        return with_service(
            std::string(R"({"id":"a.b","name":"A","cpp":{"type":"A","header":"a.hpp"},)"
                        R"("methods":[)") +
            std::string(body) + "]}");
    };
    check(code_of(method(
              R"({"name":"m","params":[{"name":"x","type":"number"}],"returns":"void"})")) == "",
          "an identifier-shaped record name is accepted by shape");
    check(code_of(
              method(R"({"name":"m","params":[{"name":"x","type":"list<>"}],"returns":"void"})")) ==
              "TESSERA_SVC_MANIFEST_TYPE",
          "an empty list element is a type error");
    check(
        code_of(method(R"({"name":"m","params":[{"name":"x","type":"void"}],"returns":"void"})")) ==
            "TESSERA_SVC_MANIFEST_TYPE",
        "void is not a parameter type");
    check(code_of(method(R"({"name":"m","params":[],"returns":"optional<void>"})")) ==
              "TESSERA_SVC_MANIFEST_TYPE",
          "void cannot be wrapped");
    check(code_of(method(
              R"({"name":"m","params":[{"name":"x","type":"callback"}],"returns":"void"})")) ==
              "TESSERA_SVC_MANIFEST_TYPE",
          "an IR-only word such as callback is not a service type");
    check(code_of(method(R"({"name":"m","params":[],"returns":"a b"})")) ==
              "TESSERA_SVC_MANIFEST_TYPE",
          "a spelling with a space is a type error");
    check(code_of(method(R"({"name":"m","params":[],"returns":"void"},)"
                         R"({"name":"m","params":[],"returns":"int"})")) ==
              "TESSERA_SVC_MANIFEST_DUPLICATE",
          "two methods with one name are a duplicate");
    const std::string one =
        R"({"id":"a.b","name":"A","cpp":{"type":"A","header":"a.hpp"},"methods":[]})";
    check(code_of(std::string(R"({"version":1,"services":[)") + one + "," + one + "]}") ==
              "TESSERA_SVC_MANIFEST_DUPLICATE",
          "two services with one id and name are a duplicate");
    const auto bad = svc::parse_services_manifest(
        method(R"({"name":"m","params":[{"name":"x","type":"list<>"}],"returns":"void"})"));
    check(!bad && bad.error().pointer == "/services/0/methods/0/params/0/type",
          "the error carries the JSON pointer of the offending value");
}

// `observables` (services-manifest-v1.md section 2): a service-owned `Observable<T>` TSX may read.
void observables() {
    const std::string head =
        R"({"id":"a.b","name":"A","cpp":{"type":"A","header":"a.hpp"},"methods":[)";
    const auto with = [&](std::string_view methods, std::string_view observables) {
        return with_service(head + std::string(methods) + R"(],"observables":[)" +
                            std::string(observables) + "]}");
    };
    const auto parsed = svc::parse_services_manifest(
        with("", R"({"name":"title","type":"string"},{"name":"route","type":"Route"})"));
    check(parsed.has_value() && parsed->services[0].observables.size() == 2 &&
              parsed->services[0].find_observable("route") != nullptr &&
              parsed->services[0].find_observable("route")->type == "Route" &&
              parsed->services[0].find_observable("nope") == nullptr,
          "observables parse and are found by name");
    check(code_of(with("", R"({"name":"t","type":"void"})")) == "TESSERA_SVC_MANIFEST_TYPE",
          "an observable of void is a type error");
    check(code_of(with("", R"({"name":"t","type":"a b"})")) == "TESSERA_SVC_MANIFEST_TYPE",
          "an observable with a bad spelling is a type error");
    check(code_of(with("", R"({"name":"1x","type":"int"})")) == "TESSERA_SVC_MANIFEST_SYNTAX",
          "an observable name must be an identifier");
    check(code_of(with("", R"({"name":"t"})")) == "TESSERA_SVC_MANIFEST_SYNTAX",
          "an observable needs a type");
    check(code_of(with("", R"({"name":"t","type":"int","extra":1})")) ==
              "TESSERA_SVC_MANIFEST_UNKNOWN_KEY",
          "an unknown key of an observable is rejected");
    check(code_of(with("", R"({"name":"t","type":"int"},{"name":"t","type":"int"})")) ==
              "TESSERA_SVC_MANIFEST_DUPLICATE",
          "two observables with one name are a duplicate");
    check(code_of(with(R"({"name":"t","params":[],"returns":"void"})",
                       R"({"name":"t","type":"int"})")) == "TESSERA_SVC_MANIFEST_DUPLICATE",
          "an observable and a method cannot share the C++ member name");
    check(code_of(with_service(head + R"(],"observables":{})")) == "TESSERA_SVC_MANIFEST_SYNTAX",
          "observables must be an array");
    const auto keyed = svc::parse_services_manifest(
        with("", R"({"name":"param","type":"string","keyed":true},{"name":"plain","type":"int"})"));
    check(keyed.has_value() && keyed->services[0].find_observable("param")->keyed &&
              !keyed->services[0].find_observable("plain")->keyed,
          "keyed marks an accessor taking a string key; it defaults to false");
    check(code_of(with("", R"({"name":"p","type":"string","keyed":"yes"})")) ==
              "TESSERA_SVC_MANIFEST_SYNTAX",
          "keyed must be a boolean");
}

// `cpp.type`/`cpp.header` are emitted verbatim into the generated base (docs/design/security.md
// section 2, #1474): a value that closes the string literal and starts a declaration must be
// rejected at the reader, naming the service and the field.
void cpp_spelling_is_validated() {
    const auto service_with = [](std::string_view cpp) {
        return with_service(std::string(R"({"id":"a.b","name":"Nav","cpp":)") + std::string(cpp) +
                            R"(,"methods":[]})");
    };
    const auto pointer = [](std::string_view text) {
        const auto parsed = svc::parse_services_manifest(text);
        return parsed ? std::string() : parsed.error().pointer;
    };

    // Valid spellings stay accepted: qualified, template, const and pointer/reference forms.
    for (const std::string_view type :
         {R"("demo::Navigator")", R"("const demo::T&")", R"("ns::Store<int>")",
          R"("::tessera::appfw::HttpService")", R"("demo::Map<std::string, demo::Value>")"}) {
        check(code_of(service_with(R"({"type":)" + std::string(type) + R"(,"header":"a.hpp"})")) ==
                  "",
              std::string("a practical C++ type spelling is accepted: ") + std::string(type));
    }

    // A quote that closes the literal and injects a declaration is a syntax error at cpp/type.
    const std::string injection =
        service_with(R"({"type":"demo::Nav\"; int x = 0; //","header":"a.hpp"})");
    check(code_of(injection) == "TESSERA_SVC_MANIFEST_SYNTAX",
          "a cpp.type that injects a declaration is rejected");
    check(pointer(injection) == "/services/0/cpp/type", "the cpp.type rejection names the field");
    check(code_of(service_with(R"({"type":"a::B\n#include <x>","header":"a.hpp"})")) ==
              "TESSERA_SVC_MANIFEST_SYNTAX",
          "a newline and a preprocessor directive in cpp.type are rejected");
    check(code_of(service_with(R"({"type":"a::B;","header":"a.hpp"})")) ==
              "TESSERA_SVC_MANIFEST_SYNTAX",
          "a semicolon in cpp.type is rejected");
    check(code_of(service_with(R"({"type":"demo::Nav","header":"a.hpp\"\n#include <x>"})")) ==
              "TESSERA_SVC_MANIFEST_SYNTAX",
          "a cpp.header that closes the include directive is rejected");
    check(pointer(service_with(R"({"type":"demo::Nav","header":"a\"b.hpp"})")) ==
              "/services/0/cpp/header",
          "the cpp.header rejection names the field");
    check(code_of(service_with(R"({"type":"demo::Nav","header":"../a.hpp"})")) ==
              "TESSERA_SVC_MANIFEST_SYNTAX",
          "a cpp.header with a `..` segment is rejected");
    check(code_of(service_with(R"({"type":"demo::Nav","header":"/usr/a.hpp"})")) ==
              "TESSERA_SVC_MANIFEST_SYNTAX",
          "an absolute cpp.header is rejected");
    check(code_of(service_with(R"({"type":"demo::Nav","header":"a\\b.hpp"})")) ==
              "TESSERA_SVC_MANIFEST_SYNTAX",
          "a backslash in cpp.header is rejected");
    // The diagnostic names the service, so a project with several knows which entry is wrong.
    const auto rejected = svc::parse_services_manifest(injection);
    check(!rejected && rejected.error().message.find("Nav") != std::string::npos &&
              rejected.error().message.find("cpp.type") != std::string::npos,
          "the rejection names the service and the field");
}

} // namespace

int main() {
    observables();
    async_methods();
    idempotent_methods();
    a_valid_file_round_trips();
    each_diagnostic_has_its_code();
    types_and_duplicates();
    cpp_spelling_is_validated();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
