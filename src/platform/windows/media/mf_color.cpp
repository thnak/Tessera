// SPDX-License-Identifier: MIT

#include "mf_color.hpp"

namespace tessera::platform::windows {

using rendering::rhi::ChromaSiting;
using rendering::rhi::YuvMatrix;
using rendering::rhi::YuvPrimaries;
using rendering::rhi::YuvRange;
using rendering::rhi::YuvTransfer;

MfColorTags color_tags(IMFMediaType& type) {
    MfColorTags tags;
    tags.matrix = MFGetAttributeUINT32(&type, MF_MT_YUV_MATRIX, tags.matrix);
    tags.range = MFGetAttributeUINT32(&type, MF_MT_VIDEO_NOMINAL_RANGE, tags.range);
    tags.primaries = MFGetAttributeUINT32(&type, MF_MT_VIDEO_PRIMARIES, tags.primaries);
    tags.transfer = MFGetAttributeUINT32(&type, MF_MT_TRANSFER_FUNCTION, tags.transfer);
    tags.siting = MFGetAttributeUINT32(&type, MF_MT_VIDEO_CHROMA_SITING, tags.siting);
    tags.content_peak = MFGetAttributeUINT32(&type, MF_MT_MAX_LUMINANCE_LEVEL, 0);
    tags.mastering_peak = MFGetAttributeUINT32(&type, MF_MT_MAX_MASTERING_LUMINANCE, 0);
    return tags;
}

rendering::rhi::YuvColorInfo color_info(const MfColorTags& tags, std::uint32_t height) noexcept {
    rendering::rhi::YuvColorInfo color;
    switch (tags.matrix) {
    case MFVideoTransferMatrix_BT709:
        color.matrix = YuvMatrix::Bt709;
        break;
    case MFVideoTransferMatrix_BT601:
    case MFVideoTransferMatrix_SMPTE240M:
        color.matrix = YuvMatrix::Bt601;
        break;
    case MFVideoTransferMatrix_BT2020_10:
    case MFVideoTransferMatrix_BT2020_12:
        color.matrix = YuvMatrix::Bt2020;
        break;
    default:
        // An untagged stream: BT.2020 when the rest says so, else high definition is BT.709 and
        // anything smaller BT.601.
        color.matrix = tags.primaries == MFVideoPrimaries_BT2020 ||
                               tags.transfer == MFVideoTransFunc_2084 ||
                               tags.transfer == MFVideoTransFunc_HLG
                           ? YuvMatrix::Bt2020
                       : height >= 720 ? YuvMatrix::Bt709
                                       : YuvMatrix::Bt601;
        break;
    }
    color.range = tags.range == MFNominalRange_0_255 ? YuvRange::Full : YuvRange::Limited;
    if (tags.primaries == MFVideoPrimaries_BT2020) {
        color.primaries = YuvPrimaries::Bt2020;
    } else if (tags.primaries != MFVideoPrimaries_Unknown) {
        color.primaries = YuvPrimaries::Bt709;
    }
    if (tags.transfer == MFVideoTransFunc_2084) {
        color.transfer = YuvTransfer::Pq;
        // The content's own peak is the tighter bound; both are optional.
        color.peak_nits =
            static_cast<float>(tags.content_peak != 0 ? tags.content_peak : tags.mastering_peak);
    } else if (tags.transfer == MFVideoTransFunc_HLG) {
        color.transfer = YuvTransfer::Hlg;
    }
    const bool on_the_column = (tags.siting & MFVideoChromaSubsampling_Horizontally_Cosited) != 0;
    const bool on_the_row = (tags.siting & MFVideoChromaSubsampling_Vertically_Cosited) != 0;
    const bool untold = (tags.siting & MFVideoChromaSubsampling_Cosited) == 0;
    if ((on_the_column && on_the_row) || (untold && color.primaries == YuvPrimaries::Bt2020)) {
        color.siting = ChromaSiting::TopLeft; // what BT.2020 prescribes when the stream is silent
    } else if (!on_the_column && !untold) {
        color.siting = ChromaSiting::Center;
    }
    return color;
}

} // namespace tessera::platform::windows
