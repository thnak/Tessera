# SPDX-License-Identifier: MIT

# QR code encoding (docs/specs/components/QRCode.md): the TSX builtin `qrPath`, called by generated
# components and by the evaluator. A static library, so an app that never calls it links none of it.
add_library(tessera_qr STATIC qr_code.cpp)

target_include_directories(tessera_qr PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_link_libraries(tessera_qr PRIVATE tessera_qrcodegen)

target_compile_features(tessera_qr PUBLIC cxx_std_23)
