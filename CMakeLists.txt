cmake_minimum_required(VERSION 3.20)
project(DiscordWebView CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# WebViewWindow is the git submodule in this folder by default. Point this at another checkout if it lives elsewhere.
set(WEBVIEW_WINDOW_DIR "${CMAKE_CURRENT_SOURCE_DIR}/WebViewWindow" CACHE PATH "Path to the WebViewWindow checkout")

set(WEBVIEW_WINDOW_BUILD_EXAMPLE OFF CACHE BOOL "" FORCE)
add_subdirectory("${WEBVIEW_WINDOW_DIR}" WebViewWindow)

# The host file defines the desktop functions for the platform being built.
if(WIN32)
    set(DW_PLATFORM windows)
    set(DW_HOST src/Host.windows.cpp)
else()
    set(DW_PLATFORM linux)
    set(DW_HOST src/Host.linux.cpp)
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
    src/MainWindow.cpp
    src/UiWindow.cpp
    ${DW_HOST}
    ${DW_UI_GENERATED}
)
target_link_libraries(discord_webview PRIVATE webview_window)
target_compile_definitions(discord_webview PRIVATE DW_BUILD_NUMBER=${DW_BUILD_NUMBER})
target_include_directories(discord_webview PRIVATE src)

# The executable goes to bin/<platform>/<config>, the same layout as gwdevhub_gwlauncher.
set_target_properties(discord_webview PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/bin/${DW_PLATFORM}/$<LOWER_CASE:$<CONFIG>>")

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
endif()
