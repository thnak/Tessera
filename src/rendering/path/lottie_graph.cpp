// SPDX-License-Identifier: MIT
//
// The reference checks of one Lottie document. JSON through the RapidJSON that ThorVG's Lottie
// loader vendors, so both read the same grammar.

#include "lottie_graph.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
// ThorVG's copy leaves the assertion empty, which warns in this project's build.
#define RAPIDJSON_ASSERT(x) static_cast<void>(0)
#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include <rapidjson/document.h>
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace tessera::rendering::path {
namespace {

constexpr std::uint32_t kMaxNesting = 16;
constexpr std::uint64_t kMaxExpandedLayers = 10000;

using Value = rapidjson::Value;

const Value* member(const Value& object, const char* name) {
    if (!object.IsObject()) {
        return nullptr;
    }
    const auto found = object.FindMember(name);
    return found == object.MemberEnd() ? nullptr : &found->value;
}

// The array member of that name, or null.
const Value* array(const Value& object, const char* name) {
    const Value* value = member(object, name);
    return value != nullptr && value->IsArray() ? value : nullptr;
}

std::optional<int> number(const Value& object, const char* name) {
    const Value* value = member(object, name);
    if (value == nullptr || !value->IsInt()) {
        return std::nullopt;
    }
    return value->GetInt();
}

// The `parent` and matte links of one layer list must not loop.
[[nodiscard]] bool links_are_acyclic(const Value& layers) {
    const std::size_t count = layers.Size();
    std::unordered_map<int, std::size_t> by_index;
    for (rapidjson::SizeType i = 0; i < layers.Size(); ++i) {
        if (const auto index = number(layers[i], "ind")) {
            by_index.emplace(*index, i);
        }
    }
    std::vector<std::vector<std::size_t>> links(count);
    for (rapidjson::SizeType i = 0; i < layers.Size(); ++i) {
        for (const char* key : {"parent", "tp"}) {
            if (const auto index = number(layers[i], key)) {
                if (const auto found = by_index.find(*index); found != by_index.end()) {
                    links[i].push_back(found->second);
                }
            }
        }
        // A matte with no named source uses the layer above.
        if (member(layers[i], "tt") != nullptr && member(layers[i], "tp") == nullptr && i > 0) {
            links[i].push_back(i - 1);
        }
    }
    enum class Mark : std::uint8_t { unseen, open, done };
    std::vector<Mark> marks(count, Mark::unseen);
    std::vector<std::pair<std::size_t, std::size_t>> stack; // node, next link
    for (std::size_t root = 0; root < count; ++root) {
        if (marks[root] != Mark::unseen) {
            continue;
        }
        stack.assign(1, {root, 0});
        marks[root] = Mark::open;
        while (!stack.empty()) {
            const std::size_t node = stack.back().first;
            if (stack.back().second == links[node].size()) {
                marks[node] = Mark::done;
                stack.pop_back();
                continue;
            }
            const std::size_t next = links[node][stack.back().second++];
            if (marks[next] == Mark::open) {
                return false;
            }
            if (marks[next] == Mark::unseen) {
                marks[next] = Mark::open;
                stack.emplace_back(next, 0);
            }
        }
    }
    return true;
}

struct Expansion {
    std::unordered_map<std::string_view, const Value*> compositions; // asset id -> layers
    std::unordered_map<const Value*, std::uint64_t> sizes;           // memo, by layer list
    std::vector<const Value*> open;

    // The layers of `layers` with every precomposition expanded.
    [[nodiscard]] std::expected<std::uint64_t, LottieError> size(const Value& layers) {
        if (const auto known = sizes.find(&layers); known != sizes.end()) {
            return known->second;
        }
        if (open.size() >= kMaxNesting) {
            return std::unexpected(LottieError::limit_exceeded);
        }
        for (const Value* outer : open) {
            if (outer == &layers) {
                return std::unexpected(LottieError::malformed);
            }
        }
        if (layers.Size() > kMaxExpandedLayers || !links_are_acyclic(layers)) {
            return std::unexpected(layers.Size() > kMaxExpandedLayers ? LottieError::limit_exceeded
                                                                      : LottieError::malformed);
        }
        open.push_back(&layers);
        std::uint64_t total = 0;
        for (const Value& layer : layers.GetArray()) {
            ++total;
            const Value* id = member(layer, "refId");
            if (id != nullptr && id->IsString()) {
                const auto found =
                    compositions.find(std::string_view(id->GetString(), id->GetStringLength()));
                if (found != compositions.end()) {
                    const auto inner = size(*found->second);
                    if (!inner) {
                        return inner;
                    }
                    total += *inner;
                }
            }
            if (total > kMaxExpandedLayers) {
                return std::unexpected(LottieError::limit_exceeded);
            }
        }
        open.pop_back();
        sizes.emplace(&layers, total);
        return total;
    }
};

} // namespace

std::expected<void, LottieError> check_lottie_graph(std::span<const std::byte> bytes) {
    rapidjson::Document document;
    document.Parse(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    if (document.HasParseError()) {
        return std::unexpected(LottieError::malformed);
    }
    const Value* layers = array(document, "layers");
    if (layers == nullptr) {
        return std::unexpected(LottieError::malformed);
    }
    Expansion expansion;
    if (const Value* assets = array(document, "assets")) {
        for (const Value& asset : assets->GetArray()) {
            const Value* id = member(asset, "id");
            const Value* inner = array(asset, "layers");
            if (id != nullptr && id->IsString() && inner != nullptr) {
                expansion.compositions.emplace(
                    std::string_view(id->GetString(), id->GetStringLength()), inner);
            }
        }
    }
    if (const auto size = expansion.size(*layers); !size) {
        return std::unexpected(size.error());
    }
    // A composition nothing refers to is still built by the loader.
    for (const auto& [id, inner] : expansion.compositions) {
        if (const auto size = expansion.size(*inner); !size) {
            return std::unexpected(size.error());
        }
    }
    return {};
}

} // namespace tessera::rendering::path
