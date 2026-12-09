cmake_minimum_required(VERSION 3.20)

# Runs the core logic's checks. Platform-neutral sources only: no platform host files. The JSON header comes from WebViewWindow,
# which the project already needs, so these tests are added from the root CMakeLists after WEBVIEW_WINDOW_DIR is set.
add_executable(core_tests
    main.cpp
    PermissionsTest.cpp
    GatewayTest.cpp
    GatewaySessionTest.cpp
    UnreadTest.cpp
    ModelTest.cpp
    ReactionsAndEmbedsTest.cpp
    MembersTest.cpp
    ../core/discord/Permissions.cpp
    ../core/discord/Gateway.cpp
    ../core/discord/GatewaySession.cpp
    ../core/discord/Unread.cpp
    ../core/discord/Store.cpp
    ../core/discord/ReactionChange.cpp
    ../core/discord/Model.cpp
    ../core/discord/Decode.cpp
    ../core/discord/Members.cpp
)
target_include_directories(core_tests PRIVATE
    ../core/discord
    "${WEBVIEW_WINDOW_DIR}/third_party/nlohmann/include"
)
target_link_libraries(core_tests PRIVATE vendored_sqlite)
target_compile_features(core_tests PRIVATE cxx_std_20)
target_compile_options(core_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)

add_test(NAME core_tests COMMAND core_tests)
