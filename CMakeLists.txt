cmake_minimum_required(VERSION 3.20)
project(DiscordWebView C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Debug builds define _DEBUG (MSVC does this itself). The debug endpoint is compiled only when it is defined, so other configurations
# don't contain it at all.
if(NOT WIN32)
    add_compile_definitions($<$<CONFIG:Debug>:_DEBUG>)
endif()

# WebViewWindow is the git submodule in this folder by default. Point this at another checkout if it lives elsewhere.
set(WEBVIEW_WINDOW_DIR "${CMAKE_CURRENT_SOURCE_DIR}/WebViewWindow" CACHE PATH "Path to the WebViewWindow checkout")

set(WEBVIEW_WINDOW_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
add_subdirectory("${WEBVIEW_WINDOW_DIR}" WebViewWindow)

# The host file defines the desktop functions for the platform being built.
if(WIN32)
    set(DW_PLATFORM windows)
    set(DW_HOST src/Host.windows.cpp)
    set(DW_HTTP src/Http.windows.cpp)
    set(DW_BADGE src/AppBadge.windows.cpp)
    set(DW_WEBSOCKET src/WebSocket.windows.cpp)
    set(DW_OWNER_FILE src/OwnerOnlyFile.windows.cpp)
else()
    set(DW_PLATFORM linux)
    set(DW_HOST src/Host.linux.cpp)
    set(DW_HTTP src/Http.linux.cpp)
    set(DW_BADGE src/AppBadge.linux.cpp)
    set(DW_WEBSOCKET src/WebSocket.linux.cpp)
    set(DW_OWNER_FILE src/OwnerOnlyFile.linux.cpp)
endif()

# The build number is the commit count, which the release tags carry and the update check compares against. CI passes it in when
# there's no .git.
if(NOT DEFINED DW_BUILD_NUMBER)
    execute_process(COMMAND git rev-list --count HEAD
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        OUTPUT_VARIABLE DW_BUILD_NUMBER OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET RESULT_VARIABLE DW_BUILD_NUMBER_RESULT)
    if(NOT DW_BUILD_NUMBER_RESULT EQUAL 0)
        set(DW_BUILD_NUMBER 0)
    endif()
endif()
message(STATUS "Build number: ${DW_BUILD_NUMBER}")

# The React page built by frontend/ (npm run build) is compiled into the program, so it needs no files beside it.
set(DW_UI_PAGE "${CMAKE_CURRENT_SOURCE_DIR}/frontend/dist/index.html")
set(DW_UI_GENERATED "${CMAKE_CURRENT_BINARY_DIR}/generated/uiPageHtml.cpp")
if(NOT EXISTS "${DW_UI_PAGE}")
    message(FATAL_ERROR "The UI page is missing. Build it with: cd frontend && npm ci && npm run build")
endif()
add_custom_command(OUTPUT "${DW_UI_GENERATED}"
    COMMAND ${CMAKE_COMMAND} -DINPUT=${DW_UI_PAGE} -DOUTPUT=${DW_UI_GENERATED} -DFUNCTION=uiPageHtml
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedFile.cmake
    DEPENDS "${DW_UI_PAGE}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedFile.cmake"
    COMMENT "Embedding the UI page")

add_executable(discord_webview
    src/Application.cpp
    src/DiscordWindow.cpp
    src/ProgressWindow.cpp
    src/SettingsWindow.cpp
    src/Sha256.cpp
    src/UpdateCheck.cpp
    src/main.cpp
    src/Downloads.cpp
    src/PagePermissions.cpp
    src/Account.cpp
    src/DiscordApi.cpp
    src/LinkPreview.cpp
    src/WebSocketFrame.cpp
    core/discord/Gateway.cpp
    core/discord/GatewaySession.cpp
    core/discord/Unread.cpp
    core/discord/Permissions.cpp
    core/discord/ReactionChange.cpp
    core/discord/Protobuf.cpp
    ${DW_WEBSOCKET}
    src/GatewayClient.cpp
    ${DW_HTTP}
    ${DW_BADGE}
    core/discord/Store.cpp
    core/discord/Members.cpp
    ${DW_OWNER_FILE}
    src/MainWindow.cpp
    src/UiWindow.cpp
    ${DW_HOST}
    ${DW_UI_GENERATED}
)
target_link_libraries(discord_webview PRIVATE webview_window)
if(NOT WIN32)
    # The live connection's TLS comes from OpenSSL on Linux. Windows uses its own secure channel instead.
    find_package(OpenSSL REQUIRED)
    find_package(Threads REQUIRED)
    target_link_libraries(discord_webview PRIVATE OpenSSL::SSL OpenSSL::Crypto Threads::Threads)
endif()

# SQLite, built from the copy in third_party/sqlite on every platform, so the store doesn't depend on what the system has installed. The
# options keep it small: no extension loading, no deprecated interfaces, and no memory statistics.
add_library(vendored_sqlite STATIC third_party/sqlite/sqlite3.c)
target_include_directories(vendored_sqlite PUBLIC third_party/sqlite)
target_compile_definitions(vendored_sqlite PRIVATE SQLITE_DQS=0 SQLITE_OMIT_LOAD_EXTENSION SQLITE_OMIT_DEPRECATED SQLITE_DEFAULT_MEMSTATUS=0)
if(MSVC)
    target_compile_options(vendored_sqlite PRIVATE /w)
else()
    target_compile_options(vendored_sqlite PRIVATE -w)
endif()
if(NOT WIN32)
    target_link_libraries(vendored_sqlite PRIVATE Threads::Threads)
endif()
target_link_libraries(discord_webview PRIVATE vendored_sqlite)

target_compile_definitions(discord_webview PRIVATE DW_BUILD_NUMBER=${DW_BUILD_NUMBER})
target_include_directories(discord_webview PRIVATE src core/discord)

# The executable goes to bin/<platform>/<config>, the same layout as gwdevhub_gwlauncher.
set_target_properties(discord_webview PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/bin/${DW_PLATFORM}/$<LOWER_CASE:$<CONFIG>>")

# The WebRTC shim: a WebKitGTK web process extension that gives the pages an RTCPeerConnection, which the system's WebKitGTK lacks
# (see shim/webrtc). The program loads it only with --webrtc-shim, from the webprocess folder beside it. It's built where the WebKitGTK
# extension headers and the GStreamer WebRTC headers are installed; without them the program is built without it.
if(UNIX AND NOT APPLE)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(DW_WEBRTC_SHIM QUIET webkit2gtk-web-extension-4.1 javascriptcoregtk-4.1 gstreamer-webrtc-1.0 gstreamer-sdp-1.0)
    endif()
    if(DW_WEBRTC_SHIM_FOUND)
        add_library(dwrtc_web_extension MODULE shim/webrtc/dwrtc_ext.c)
        target_include_directories(dwrtc_web_extension PRIVATE ${DW_WEBRTC_SHIM_INCLUDE_DIRS})
        target_compile_options(dwrtc_web_extension PRIVATE ${DW_WEBRTC_SHIM_CFLAGS_OTHER} -DGST_USE_UNSTABLE_API)
        set_target_properties(dwrtc_web_extension PROPERTIES
            OUTPUT_NAME dwrtc_ext
            LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/bin/${DW_PLATFORM}/$<LOWER_CASE:$<CONFIG>>/webprocess")
    else()
        message(STATUS "The WebRTC shim isn't built: install libwebkit2gtk-4.1-dev and libgstreamer-plugins-bad1.0-dev")
    endif()
endif()

if(WIN32)
    target_link_options(discord_webview PRIVATE -static -mwindows)
    # The program carries WebView2Loader.dll, which the library writes beside the executable at start: the release is the executable alone.
    webview_window_embed_loader(discord_webview)
endif()

# The unit tests: the core tests, and the tests of the logic the program keeps apart from the windows. Off by default: configure with
# -DDW_BUILD_TESTS=ON, then run ctest in the build folder. The core tests use the nlohmann/json that WebViewWindow vendors.
option(DW_BUILD_TESTS "Build the unit tests" OFF)
if(DW_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)

    add_executable(permission_policy_test tests/PagePermissions_test.cpp src/PagePermissions.cpp)
    target_include_directories(permission_policy_test PRIVATE src)
    target_link_libraries(permission_policy_test PRIVATE webview_window)
    add_test(NAME permission_policy COMMAND permission_policy_test)

    add_executable(downloads_test tests/Downloads_test.cpp src/Downloads.cpp)
    target_include_directories(downloads_test PRIVATE src)
    add_test(NAME downloads COMMAND downloads_test)

    add_executable(account_test tests/Account_test.cpp src/Account.cpp)
    target_include_directories(account_test PRIVATE src "${WEBVIEW_WINDOW_DIR}/third_party/nlohmann/include")
    add_test(NAME account COMMAND account_test)

    add_executable(link_preview_test tests/LinkPreview_test.cpp src/LinkPreview.cpp)
    target_include_directories(link_preview_test PRIVATE src)
    add_test(NAME link_preview COMMAND link_preview_test)

    add_executable(discord_api_test tests/DiscordApi_test.cpp src/DiscordApi.cpp)
    target_include_directories(discord_api_test PRIVATE src "${WEBVIEW_WINDOW_DIR}/third_party/nlohmann/include")
    add_test(NAME discord_api COMMAND discord_api_test)

    add_executable(reaction_change_test tests/ReactionChange_test.cpp core/discord/ReactionChange.cpp)
    target_include_directories(reaction_change_test PRIVATE core/discord "${WEBVIEW_WINDOW_DIR}/third_party/nlohmann/include")
    add_test(NAME reaction_change COMMAND reaction_change_test)

    add_executable(store_test tests/Store_test.cpp core/discord/Store.cpp core/discord/ReactionChange.cpp)
    target_include_directories(store_test PRIVATE core/discord "${WEBVIEW_WINDOW_DIR}/third_party/nlohmann/include")
    target_link_libraries(store_test PRIVATE vendored_sqlite)
    add_test(NAME store COMMAND store_test)

    add_executable(websocket_frame_test tests/WebSocketFrame_test.cpp src/WebSocketFrame.cpp)
    target_include_directories(websocket_frame_test PRIVATE src core/discord "${WEBVIEW_WINDOW_DIR}/third_party/nlohmann/include")
    add_test(NAME websocket_frame COMMAND websocket_frame_test)

    add_executable(protobuf_test tests/Protobuf_test.cpp core/discord/Protobuf.cpp)
    target_include_directories(protobuf_test PRIVATE core/discord)
    add_test(NAME protobuf COMMAND protobuf_test)
endif()
