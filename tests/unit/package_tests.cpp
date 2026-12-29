// SPDX-License-Identifier: MIT

// The pure parts of `tessera package` (docs/specs/packaging-v1.md): the archive writers and the
// validation of the `package` table. The formats themselves are checked by
// scripts/ci/package_e2e.py.

#include "archive.hpp"
#include "package_config.hpp"
#include "tessera/harness/json_parse.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>

extern "C" char* stbi_zlib_decode_noheader_malloc(const char* buffer, int len, int* outlen);

namespace {

using namespace tessera::packaging;

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

void test_digests() {
    check(crc32("123456789") == 0xCBF43926U, "crc32 known answer");
    check(base64("") == "" && base64("f") == "Zg==" && base64("fo") == "Zm8=" &&
              base64("foobar") == "Zm9vYmFy",
          "base64 known answers");
}

void test_tar() {
    const Tree tree{{"b/long", "two", kModeExecutable}, {"a", "one"}};
    const auto first = write_tar(tree, 100);
    const auto second = write_tar({tree[1], tree[0]}, 100);
    check(first && second && *first == *second, "tar does not depend on the input order");
    check(first && first->size() % 512 == 0, "tar is made of 512-byte blocks");
    check(first && first->compare(0, 2, std::string("a\0", 2)) == 0, "entries are sorted");
    const std::string deep = std::string(90, 'd') + "/" + std::string(90, 'f');
    check(write_tar({{deep, "x"}}, 0).has_value(), "a long path splits into the ustar prefix");
    check(!write_tar({{std::string(200, 'f'), "x"}}, 0).has_value(), "an unsplittable path fails");
}

void test_gzip() {
    std::string text;
    for (int i = 0; i < 500; ++i) {
        text += "tessera ";
    }
    const auto packed = gzip(text);
    check(packed && packed->size() < text.size() / 4, "gzip compresses");
    if (!packed) {
        return;
    }
    int length = 0;
    char* raw = stbi_zlib_decode_noheader_malloc(packed->data() + 10,
                                                 static_cast<int>(packed->size() - 18), &length);
    check(raw != nullptr && std::string(raw, static_cast<std::size_t>(length)) == text,
          "gzip round-trips");
    std::free(raw);
}

void test_zip() {
    const auto zip = write_zip({{"a", "data"}}, 0, Compression::Stored);
    check(zip && zip->starts_with("PK\x03\x04"), "zip starts with a local header");
    check(zip && zip->find("PK\x06\x06") == std::string::npos, "no ZIP64 records by default");
    const auto wide = write_zip({{"a", "data"}}, 0, Compression::Stored, true);
    check(wide && wide->find("PK\x06\x06") != std::string::npos, "ZIP64 end records on request");
}

bool accepts(const char* json) {
    const auto document = tessera::harness::parse_json(json);
    return document && read_package_config(*document).has_value();
}

void test_config() {
    check(accepts("{}"), "the table is optional");
    check(accepts(R"({"package":{"perMachine":true,"protocols":["x-app"],
        "data":[{"kind":"cache","path":"com.acme.app/thumbs"}],
        "fileAssociations":[{"extension":"note","mimeType":"application/x-note","name":"Note"}]}})"),
          "a full table");
    for (const char* bad :
         {R"({"package":{"data":[{"kind":"cache","path":".."}]}})",
          R"({"package":{"data":[{"kind":"cache","path":"/etc"}]}})",
          R"({"package":{"data":[{"kind":"cache","path":"a/../b"}]}})",
          R"({"package":{"data":[{"kind":"cache","path":"a';rm"}]}})",
          R"({"package":{"data":[{"kind":"logs","path":"a"}]}})",
          R"({"package":{"protocols":["x y"]}})",
          R"({"package":{"fileAssociations":[{"extension":"a","mimeType":"plain","name":"A"}]}})",
          R"({"package":{"msixPublisher":"Acme"}})", R"({"package":{"surprise":1}})",
          R"({"package":[]})"}) {
        check(!accepts(bad), bad);
    }
}

} // namespace

int main() {
    test_digests();
    test_tar();
    test_gzip();
    test_zip();
    test_config();
    return failures == 0 ? 0 : 1;
}
