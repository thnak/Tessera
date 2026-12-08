# SPDX-License-Identifier: MIT

# Pure integer time model (docs/design/chart-time-model.md): Instant, DateTimeOffset, LocalDateTime,
# DateOnly, strict ISO 8601, UTC / fixed-offset zones and the zone provider seam. No clock, no locale,
# no dependency.
add_library(tessera_time STATIC
    iso8601.cpp
    time_error.cpp
    time_zone.cpp
    zone_database.cpp)

target_include_directories(tessera_time PUBLIC
    ${PROJECT_SOURCE_DIR}/include)

target_compile_features(tessera_time PUBLIC cxx_std_23)
