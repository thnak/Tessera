// SPDX-License-Identifier: MIT
// Developer-owned: written once by tessera_codegen and never rewritten. Edit freely.
// The generated base is MessageCard.g.hpp (regenerated, never edited).
#pragma once

#include "MessageCard.g.hpp"

namespace guibench {

class MessageCard final : public gen::MessageCardBase<MessageCard> {
  private:
    friend struct gen::MessageCardBase<MessageCard>;
};

// The base's member bodies are compiled once, in MessageCard.cpp.
extern template struct gen::MessageCardBase<MessageCard>;

} // namespace guibench
