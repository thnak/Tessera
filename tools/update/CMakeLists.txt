# SPDX-License-Identifier: MIT

add_executable(tessera_update_tool
    main.cpp
    tool_support.cpp)
set_target_properties(tessera_update_tool PROPERTIES OUTPUT_NAME tessera-update)
target_link_libraries(tessera_update_tool PRIVATE tessera_appfw_update_publish)
if (WIN32)
    target_link_libraries(tessera_update_tool PRIVATE bcrypt)
endif ()
