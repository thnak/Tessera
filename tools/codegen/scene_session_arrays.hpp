// SPDX-License-Identifier: MIT

// The preview session's field arrays (ADR-165). The row keys are ordinary component state and each
// row is a Form of the session with its own controller; this holds what the generated
// `forms::FieldArray` holds beyond that (the next key and the values of appended rows), runs the
// `fieldArray` actions, and does the array half of submit and reset.
#pragma once

#include "scene_build.hpp"
#include "tessera/compiler/eval/evaluator.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace tessera::compiler::codegen::cli {

struct PreviewFormState;
using PreviewForms = std::vector<std::unique_ptr<PreviewFormState>>;

class PreviewFieldArrays {
public:
    // The arrays of the tree just built.
    void remember(const std::vector<SceneFormArray>& arrays) {
        arrays_ = arrays;
    }
    // The values a new row controller starts from.
    void seed(SceneFormBinding& row) const;
    // An action is applied after its handler returned, because a handler writes its state back.
    void queue(std::size_t frame, const std::string& target, const std::string& method,
               const std::vector<eval::Value>& args);
    void apply(std::vector<SceneInstanceFrame>& frames);
    // The row controllers of the Form at `owner`, in document order.
    [[nodiscard]] static std::vector<std::size_t> rows_of(const PreviewForms& forms,
                                                          std::size_t owner);
    // The index of the Form that owns row `index`, else `index`.
    [[nodiscard]] static std::size_t owner_of(const PreviewForms& forms, std::size_t index);
    // Before `onSubmit`: the values go into the state it reads (`clear` empties it after).
    void fill_data(const PreviewForms& forms, std::size_t owner,
                   std::vector<SceneInstanceFrame>& frames, bool clear) const;
    // `reset`: fresh rows with the seeded values.
    void reset(const std::string& owner, std::vector<SceneInstanceFrame>& frames);

private:
    struct State {
        std::int32_t next_key = 0;
        std::map<std::int32_t, std::vector<std::string>> values;
    };
    struct Op {
        std::size_t frame = 0;
        std::string name;
        std::string method;
        std::vector<eval::Value> args;
    };
    [[nodiscard]] State& state_of(const SceneFormArray& array);

    std::vector<SceneFormArray> arrays_;
    std::map<std::string, State> states_; // by `owner/name`
    std::vector<Op> ops_;
};

} // namespace tessera::compiler::codegen::cli
