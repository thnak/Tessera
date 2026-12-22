// SPDX-License-Identifier: MIT

#pragma once

#include "mf_api.hpp"
#include "tessera/ui/media/media_types.hpp"

namespace tessera::platform::windows {

// The Direct3D device behind the decoder is gone; a new one can go on.
[[nodiscard]] bool is_device_loss(HRESULT result) noexcept;

// `doing` names the step for the message ("opening the source"). The message carries the HRESULT
// and never a path.
[[nodiscard]] ui::media::MediaError media_error(HRESULT result, const char* doing);

} // namespace tessera::platform::windows
