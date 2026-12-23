cmake_minimum_required(VERSION 3.22)
project(kk-nohboard VERSION 2.0.1 LANGUAGES C CXX)
if(APPLE)
    enable_language(OBJC)
    enable_language(OBJCXX)
elseif(WIN32)
    enable_language(RC)
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(KK_SYSTEM_SDL "Use the SDL3 of the system instead of building it in" OFF)
option(KK_TESTS "Build the tests" ON)
option(KK_UI_TESTS "Also build the tests that open windows" ON)
option(KK_COVERAGE "Measure which code the tests go through (see tests/coverage.py)" OFF)
option(KK_WERROR "Treat warnings as errors" OFF)

# ---- SDL: windows, graphics and the tray icon, on every system ----
if(KK_SYSTEM_SDL)
    find_package(SDL3 3.4 REQUIRED)
    set(KK_SDL SDL3::SDL3)
else()
    include(FetchContent)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
    # Not used here; without them the program is smaller and starts faster.
    foreach(part AUDIO CAMERA GPU HAPTIC HIDAPI JOYSTICK POWER SENSOR)
        set(SDL_${part} OFF CACHE BOOL "" FORCE)
    endforeach()
    FetchContent_Declare(SDL3
        URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz
        URL_HASH SHA256=60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427)
    FetchContent_MakeAvailable(SDL3)
    set(KK_SDL SDL3::SDL3-static)
endif()

if(MSVC)
    message(FATAL_ERROR "Build with MinGW-w64 or Clang on Windows (see README.md)")
endif()
set(KK_WARNINGS -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
if(KK_WERROR)
    list(APPEND KK_WARNINGS -Werror)
endif()
if(KK_COVERAGE)
    list(APPEND KK_WARNINGS --coverage -O0 -g)
    add_link_options(--coverage)
endif()

# ---- layouts, styles, key codes: no window needed ----
add_library(kk-core STATIC
    src/core/keys.cpp
    src/core/library.cpp
    src/core/model.cpp
    src/core/prompts.cpp
    src/core/state.cpp
    src/core/stb.cpp)
target_include_directories(kk-core PUBLIC src)
target_include_directories(kk-core SYSTEM PUBLIC third_party third_party/json third_party/stb)
target_compile_options(kk-core PRIVATE ${KK_WARNINGS})

# ---- the keyboards, fonts and icons, packed into the program ----
file(GLOB_RECURSE KK_KEYBOARDS CONFIGURE_DEPENDS RELATIVE ${CMAKE_SOURCE_DIR} keyboards/*)
set(KK_TGZ ${CMAKE_BINARY_DIR}/keyboards.tar.gz)
add_custom_command(OUTPUT ${KK_TGZ}
    COMMAND ${CMAKE_COMMAND} -E tar czf ${KK_TGZ} --format=paxr keyboards
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
    DEPENDS ${KK_KEYBOARDS}
    COMMENT "Packing the keyboards" VERBATIM)
set(KK_ASSETS
    "Regular=${CMAKE_SOURCE_DIR}/assets/fonts/Inter-Regular.ttf"
    "SemiBold=${CMAKE_SOURCE_DIR}/assets/fonts/Inter-SemiBold.ttf"
    "Bold=${CMAKE_SOURCE_DIR}/assets/fonts/Inter-Bold.ttf"
    "Symbols=${CMAKE_SOURCE_DIR}/assets/fonts/DejaVuSans.ttf"
    "Icon=${CMAKE_SOURCE_DIR}/assets/icon.svg"
    "Keyboards=${KK_TGZ}")
set(KK_ASSET_FILES)
foreach(a ${KK_ASSETS})
    string(REGEX REPLACE "^[^=]*=" "" f "${a}")
    list(APPEND KK_ASSET_FILES ${f})
endforeach()
add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/assets.cpp
    COMMAND ${CMAKE_COMMAND} "-DOUT=${CMAKE_BINARY_DIR}/assets.cpp" "-DASSETS=${KK_ASSETS}" -P ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
    DEPENDS ${KK_ASSET_FILES} cmake/embed.cmake
    COMMENT "Packing the fonts and icons" VERBATIM)
add_library(kk-assets STATIC ${CMAKE_BINARY_DIR}/assets.cpp)
target_include_directories(kk-assets PUBLIC src)
set_source_files_properties(${CMAKE_BINARY_DIR}/assets.cpp PROPERTIES OBJECT_DEPENDS "${KK_ASSET_FILES}")

# ---- reading the keyboard and mouse ----
find_package(Threads REQUIRED)
if(WIN32)
    set(KK_INPUT src/input/windows.cpp)
elseif(APPLE)
    set(KK_INPUT src/input/macos.cpp)
else()
    set(KK_INPUT src/input/linux.cpp)
    find_path(KK_XI2_INCLUDE X11/extensions/XInput2.h REQUIRED)
endif()
add_library(kk-input STATIC src/input/input.cpp ${KK_INPUT})
target_link_libraries(kk-input PUBLIC kk-core Threads::Threads ${CMAKE_DL_LIBS})
target_compile_options(kk-input PRIVATE ${KK_WARNINGS})
if(APPLE)
    target_link_libraries(kk-input PUBLIC "-framework ApplicationServices")
endif()

# ---- Dear ImGui ----
add_library(kk-imgui STATIC
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/imgui_stdlib.cpp
    third_party/imgui/imgui_impl_sdl3.cpp
    third_party/imgui/imgui_impl_sdlrenderer3.cpp)
target_include_directories(kk-imgui SYSTEM PUBLIC third_party/imgui)
target_compile_definitions(kk-imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS IMGUI_DISABLE_DEMO_WINDOWS)
target_link_libraries(kk-imgui PUBLIC ${KK_SDL})

# ---- the program ----
file(GLOB KK_APP CONFIGURE_DEPENDS src/app/*.cpp)
list(APPEND KK_APP src/app/platform/door.cpp)
if(APPLE)
    list(APPEND KK_APP src/app/platform/macos.mm)
    if(OSXCROSS)
        list(APPEND KK_APP src/app/platform/osxcross.c)
    endif()
elseif(WIN32)
    list(APPEND KK_APP src/app/platform/windows.cpp packaging/windows/app.rc)
    set_source_files_properties(packaging/windows/app.rc PROPERTIES
        COMPILE_DEFINITIONS "KK_MAJOR=${PROJECT_VERSION_MAJOR};KK_MINOR=${PROJECT_VERSION_MINOR};KK_PATCH=${PROJECT_VERSION_PATCH}"
        INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/packaging/windows"
        OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/packaging/windows/kk-nohboard.ico;${CMAKE_SOURCE_DIR}/packaging/windows/app.manifest")
else()
    list(APPEND KK_APP src/app/platform/linux.cpp src/app/platform/hyprland.cpp)
endif()
add_executable(kk-nohboard WIN32 MACOSX_BUNDLE ${KK_APP})
target_link_libraries(kk-nohboard PRIVATE kk-core kk-input kk-imgui kk-assets)
target_include_directories(kk-nohboard SYSTEM PRIVATE third_party/nanosvg)
target_compile_options(kk-nohboard PRIVATE ${KK_WARNINGS})
target_compile_definitions(kk-nohboard PRIVATE KK_VERSION="${PROJECT_VERSION}")
if(MINGW)
    target_link_options(kk-nohboard PRIVATE -static)
elseif(APPLE)
    target_link_libraries(kk-nohboard PRIVATE "-framework Cocoa")
    set(KK_ICNS ${CMAKE_SOURCE_DIR}/packaging/macos/kk-nohboard.icns)
    target_sources(kk-nohboard PRIVATE ${KK_ICNS})
    set_source_files_properties(${KK_ICNS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    set_target_properties(kk-nohboard PROPERTIES
        OUTPUT_NAME "KK NohBoard"
        MACOSX_BUNDLE_INFO_PLIST ${CMAKE_SOURCE_DIR}/packaging/macos/Info.plist.in)
endif()

if(UNIX AND NOT APPLE)
    include(GNUInstallDirs)
    install(TARGETS kk-nohboard RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES packaging/linux/kk-nohboard.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES assets/icon.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps RENAME kk-nohboard.svg)
    install(FILES LICENSE THIRD-PARTY.md DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/kk-nohboard)
endif()

# ---- the tests ----
if(KK_TESTS)
    enable_testing()
    function(kk_test name)
        add_executable(kk-${name} tests/${name}.cpp)
        target_include_directories(kk-${name} PRIVATE src)
        target_include_directories(kk-${name} SYSTEM PRIVATE third_party)
        target_link_libraries(kk-${name} PRIVATE ${ARGN})
        target_compile_definitions(kk-${name} PRIVATE KK_SOURCE="${CMAKE_SOURCE_DIR}")
        target_compile_options(kk-${name} PRIVATE ${KK_WARNINGS})
        if(MINGW)
            target_link_options(kk-${name} PRIVATE -static)
        endif()
        add_test(NAME ${name} COMMAND kk-${name})
        set_tests_properties(${name} PROPERTIES TIMEOUT 900)
    endfunction()
    kk_test(core-tests kk-core kk-input kk-assets)
endif()

if(KK_TESTS AND KK_UI_TESTS)
    # The program once more, with an ImGui that tells the test where every button is.
    get_target_property(KK_IMGUI kk-imgui SOURCES)
    add_library(kk-imgui-test STATIC ${KK_IMGUI})
    target_include_directories(kk-imgui-test SYSTEM PUBLIC third_party/imgui)
    target_compile_definitions(kk-imgui-test PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS IMGUI_DISABLE_DEMO_WINDOWS IMGUI_ENABLE_TEST_ENGINE
        SDL_GetGlobalMouseState=kkTestMouse SDL_GetPerformanceCounter=kkTestCounter) # tests/ui-tests.cpp has its own
    target_compile_definitions(kk-imgui-test PRIVATE SDL_RenderGeometryRaw=kkTestGeometry)
    target_link_libraries(kk-imgui-test PUBLIC ${KK_SDL})
    set(KK_APP_TEST ${KK_APP})
    list(FILTER KK_APP_TEST EXCLUDE REGEX "main\\.cpp$|\\.rc$")
    add_library(kk-app-test STATIC ${KK_APP_TEST})
    target_link_libraries(kk-app-test PUBLIC kk-core kk-input kk-imgui-test kk-assets)
    target_include_directories(kk-app-test SYSTEM PUBLIC third_party/nanosvg)
    target_compile_options(kk-app-test PRIVATE ${KK_WARNINGS})
    target_compile_definitions(kk-app-test PUBLIC KK_VERSION="${PROJECT_VERSION}")
    if(APPLE)
        target_link_libraries(kk-app-test PUBLIC "-framework Cocoa")
    endif()
    kk_test(ui-tests kk-app-test)
    add_dependencies(kk-ui-tests kk-nohboard) # it starts the program too

    if(UNIX AND NOT APPLE)
        target_link_libraries(kk-ui-tests PRIVATE X11)
        kk_test(linux-tests kk-input X11 Xtst)
        target_sources(kk-linux-tests PRIVATE src/app/platform/hyprland.cpp)
        # Windows and macOS, played by tests/standin.
        kk_test(windows-tests kk-core Threads::Threads ${KK_SDL})
        target_sources(kk-windows-tests PRIVATE src/input/input.cpp src/input/windows.cpp src/app/platform/windows.cpp)
        target_include_directories(kk-windows-tests BEFORE PRIVATE tests/standin/windows)
        set_tests_properties(windows-tests PROPERTIES ENVIRONMENT "SDL_VIDEO_DRIVER=dummy")
        kk_test(macos-tests kk-core Threads::Threads)
        target_sources(kk-macos-tests PRIVATE src/input/input.cpp src/input/macos.cpp)
        target_include_directories(kk-macos-tests BEFORE PRIVATE tests/standin/macos)
    endif()
endif()
