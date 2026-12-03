cmake_minimum_required(VERSION 3.16)
project(NUchat VERSION 1.8.0 LANGUAGES CXX)

# Single-config generators (Unix Makefiles, Ninja) otherwise compile with an
# empty build type: no optimization and no debug symbols. Multi-config
# generators (Visual Studio, Xcode, Ninja Multi-Config) select the
# configuration at build time and ignore CMAKE_BUILD_TYPE.
get_property(_nuchat_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT _nuchat_multi_config)
    if(NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE Release CACHE STRING
            "Choose the type of build (Debug, Release, RelWithDebInfo, MinSizeRel)." FORCE)
        message(STATUS "CMAKE_BUILD_TYPE was not set; defaulting to Release")
    endif()
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS
        Debug Release RelWithDebInfo MinSizeRel)
endif()

# enable automoc so Qt signal/slot classes generate moc files automatically
set(CMAKE_AUTOMOC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    add_compile_options(/W4)
else()
    add_compile_options(-Wall -Wextra)
endif()

# Optional Linux/macOS CI job (and local builds) pass -DNUCHAT_ENABLE_SANITIZERS=ON.
option(NUCHAT_ENABLE_SANITIZERS
    "Build with AddressSanitizer and UndefinedBehaviorSanitizer (GCC/Clang)" OFF)
if(NUCHAT_ENABLE_SANITIZERS)
    if(MSVC)
        message(FATAL_ERROR "NUCHAT_ENABLE_SANITIZERS is supported with GCC and Clang, not MSVC.")
    endif()
    message(STATUS "AddressSanitizer and UndefinedBehaviorSanitizer enabled")
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

# find Qt6 components
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Network Concurrent Quick QuickControls2)
find_package(Python3 COMPONENTS Development)

# Lua scripting (optional)
# CMake's built-in FindLua works on all platforms; fall back to pkg-config on Unix only.
find_package(Lua QUIET)
if(NOT LUA_FOUND AND UNIX)
    include(FindPkgConfig)
    pkg_check_modules(LUA lua5.4)
    if(NOT LUA_FOUND)
        pkg_check_modules(LUA lua54)
    endif()
    if(NOT LUA_FOUND)
        pkg_check_modules(LUA lua)
    endif()
endif()
if(LUA_FOUND AND NOT LUA_INCLUDE_DIRS)
    # Normalize: CMake FindLua uses LUA_INCLUDE_DIR (singular)
    set(LUA_INCLUDE_DIRS "${LUA_INCLUDE_DIR}")
endif()

if(NOT Qt6Quick_FOUND)
    message(WARNING "Qt6 Quick component not found; QML UI may not work. Install qt6-declarative-dev (or equivalent) and re-run CMake.")
else()
    message(STATUS "Qt6::Quick found")
endif()

if(NOT Python3_FOUND)
    if(CMAKE_DISABLE_FIND_PACKAGE_Python3)
        message(STATUS "Python3 find was disabled; Python scripting will be disabled.")
    else()
        message(WARNING "Python3 development libraries not found; Python scripting will be disabled.")
    endif()
endif()

if(NOT LUA_FOUND)
    message(WARNING "Lua development libraries not found; Lua scripting will be disabled.")
endif()

include(GNUInstallDirs)

# enable CTest support
enable_testing()

# add subdirectories
add_subdirectory(src)
add_subdirectory(plugins)
add_subdirectory(tests)

# ── Install rules ──

# Desktop file and icon (Linux / freedesktop platforms only)
if(UNIX AND NOT APPLE)
    # Directories created by install (and in the .deb) are 0755.
    set(CMAKE_INSTALL_DEFAULT_DIRECTORY_PERMISSIONS
        OWNER_READ OWNER_WRITE OWNER_EXECUTE
        GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
    install(FILES resources/nuchat.desktop
            DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/applications)
    
    # Install SVG icon
    install(FILES resources/icons/nuchat.svg
            DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/scalable/apps)
    
    # Install PNG icons at various sizes
    install(FILES resources/icons/nuchat-16.png
            DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/16x16/apps
            RENAME nuchat.png)
    install(FILES resources/icons/nuchat-24.png
            DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/24x24/apps
            RENAME nuchat.png)
    install(FILES resources/icons/nuchat-32.png
            DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/32x32/apps
            RENAME nuchat.png)
    install(FILES resources/icons/nuchat-48.png
            DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/48x48/apps
            RENAME nuchat.png)
    install(FILES resources/icons/nuchat-64.png
            DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/64x64/apps
            RENAME nuchat.png)
    install(FILES resources/icons/nuchat-128.png
            DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/128x128/apps
            RENAME nuchat.png)
    install(FILES resources/icons/nuchat-256.png
            DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/256x256/apps
            RENAME nuchat.png)
    install(FILES resources/icons/nuchat-512.png
            DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/512x512/apps
            RENAME nuchat.png)
    
    # AppStream metadata (software centers, Flatpak)
    install(FILES packaging/linux/dev.nuchat.NUchat.metainfo.xml
            DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/metainfo)

    # Update the icon cache after a direct install. Skipped when staging
    # (DESTDIR, CPack, AppImage, Flatpak): package managers do it themselves.
    install(CODE "
        if(NOT DEFINED ENV{DESTDIR} AND NOT CMAKE_INSTALL_PREFIX MATCHES \"_CPack_Packages\")
            execute_process(COMMAND gtk-update-icon-cache -f -t \"\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor\" ERROR_QUIET OUTPUT_QUIET)
        endif()
    ")
endif()

# Man page and Debian package documentation (copyright, changelog) on Linux.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    install(FILES packaging/debian/copyright
            DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/doc/nuchat)
    find_program(NUCHAT_GZIP gzip)
    if(NUCHAT_GZIP)
        string(TIMESTAMP NUCHAT_DEB_DATE "%a, %d %b %Y %H:%M:%S +0000" UTC)
        file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/packaging)
        configure_file(packaging/debian/changelog.in
                       ${CMAKE_BINARY_DIR}/packaging/changelog @ONLY)
        configure_file(packaging/linux/nuchat.1
                       ${CMAKE_BINARY_DIR}/packaging/nuchat.1 COPYONLY)
        execute_process(
            COMMAND ${NUCHAT_GZIP} -9nf
                    ${CMAKE_BINARY_DIR}/packaging/changelog
                    ${CMAKE_BINARY_DIR}/packaging/nuchat.1
            RESULT_VARIABLE _nuchat_gzip_rc)
        if(_nuchat_gzip_rc EQUAL 0)
            install(FILES ${CMAKE_BINARY_DIR}/packaging/changelog.gz
                    DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/doc/nuchat)
            install(FILES ${CMAKE_BINARY_DIR}/packaging/nuchat.1.gz
                    DESTINATION ${CMAKE_INSTALL_MANDIR}/man1)
        endif()
    endif()
endif()

# macOS app bundle
if(APPLE)
    install(TARGETS nuchat BUNDLE DESTINATION /Applications)
endif()

# Windows: install binary into a flat directory and deploy all runtime dependencies
if(WIN32)
    install(TARGETS nuchat RUNTIME DESTINATION .)

    # ── Qt runtime + QML modules ───────────────────────────────────────────────
    # qt_generate_deploy_app_script (Qt 6.3+) is the officially supported
    # deployment API.  We inject QT_DEPLOY_QML_DIRS via an install(CODE) block
    # that runs *before* the generated script so that Qt's internal deploy
    # machinery passes --qmldir to windeployqt and correctly bundles all QML
    # module plugins (including QtQuick.Dialogs which is easy to miss).
    if(Qt6_VERSION VERSION_GREATER_EQUAL "6.3")
        install(CODE "set(QT_DEPLOY_QML_DIRS \"${CMAKE_SOURCE_DIR}/qml\")")
        qt_generate_deploy_app_script(
            TARGET nuchat
            OUTPUT_SCRIPT _nuchat_deploy_script
            NO_UNSUPPORTED_PLATFORM_ERROR
        )
        install(SCRIPT "${_nuchat_deploy_script}")
    else()
        # Fallback for hypothetical Qt < 6.3 builds.
        find_program(WINDEPLOYQT_EXECUTABLE windeployqt
            HINTS "${Qt6_DIR}/../../../bin"
        )
        if(WINDEPLOYQT_EXECUTABLE)
            set(_nuchat_qml_dir "${CMAKE_SOURCE_DIR}/qml")
            install(CODE "
                message(STATUS \"Running windeployqt (fallback)...\")
                execute_process(
                    COMMAND \"${WINDEPLOYQT_EXECUTABLE}\"
                            --no-translations
                            --qmldir \"${_nuchat_qml_dir}\"
                            \"\${CMAKE_INSTALL_PREFIX}/nuchat.exe\"
                    RESULT_VARIABLE _wdq_result
                    ERROR_VARIABLE  _wdq_err
                )
                if(NOT _wdq_result EQUAL 0)
                    message(WARNING \"windeployqt failed: \${_wdq_err}\")
                endif()
            ")
        else()
            message(WARNING "windeployqt not found; Qt DLLs will not be bundled.")
        endif()
    endif()

    # ── Python runtime DLL (e.g. python312.dll) ────────────────────────────────
    if(Python3_FOUND)
        get_filename_component(_py_install_dir "${Python3_EXECUTABLE}" DIRECTORY)
        set(_py_dll_name "python${Python3_VERSION_MAJOR}${Python3_VERSION_MINOR}.dll")
        find_file(PYTHON3_RUNTIME_DLL
            NAMES "${_py_dll_name}"
            HINTS "${_py_install_dir}"
                  "${Python3_RUNTIME_LIBRARY_DIRS}"
            NO_DEFAULT_PATH
        )
        if(PYTHON3_RUNTIME_DLL)
            message(STATUS "Will bundle Python runtime: ${PYTHON3_RUNTIME_DLL}")
            install(FILES "${PYTHON3_RUNTIME_DLL}" DESTINATION .)
        else()
            message(WARNING
                "${_py_dll_name} not found in Python install dir (${_py_install_dir}). "
                "Python scripting will not work unless the DLL is on PATH.")
        endif()
    endif()

    # ── Lua runtime DLL (e.g. lua54.dll) ──────────────────────────────────────
    if(LUA_FOUND)
        list(GET LUA_LIBRARIES 0 _lua_lib_first)
        get_filename_component(_lua_lib_dir "${_lua_lib_first}" DIRECTORY)
        set(_lv "${LUA_VERSION_MAJOR}${LUA_VERSION_MINOR}")
        find_file(LUA_RUNTIME_DLL
            NAMES "lua${_lv}.dll"
                  "lua${LUA_VERSION_MAJOR}.${LUA_VERSION_MINOR}.dll"
                  "lua.dll"
            HINTS "${_lua_lib_dir}"
                  "${_lua_lib_dir}/../bin"
            NO_DEFAULT_PATH
        )
        if(LUA_RUNTIME_DLL)
            message(STATUS "Will bundle Lua runtime: ${LUA_RUNTIME_DLL}")
            install(FILES "${LUA_RUNTIME_DLL}" DESTINATION .)
        else()
            message(WARNING
                "lua${_lv}.dll not found near ${_lua_lib_dir}. "
                "Lua scripting will not work unless the DLL is on PATH.")
        endif()
    endif()

    # ── Hunspell runtime DLL ───────────────────────────────────────────────────
    if(HUNSPELL_FOUND)
        find_file(HUNSPELL_RUNTIME_DLL
            NAMES "hunspell.dll" "libhunspell.dll"
                  "hunspell-1.7.dll" "hunspell-1.6.dll"
            HINTS ${HUNSPELL_LIBRARY_DIRS}
                  "${HUNSPELL_LIBRARY_DIRS}/../bin"
            NO_DEFAULT_PATH
        )
        if(HUNSPELL_RUNTIME_DLL)
            message(STATUS "Will bundle Hunspell runtime: ${HUNSPELL_RUNTIME_DLL}")
            install(FILES "${HUNSPELL_RUNTIME_DLL}" DESTINATION .)
        else()
            message(WARNING
                "hunspell.dll not found. Spell checking will not work unless the DLL is on PATH.")
        endif()
    endif()

    # ── MSVC runtime redistributables ─────────────────────────────────────────
    include(InstallRequiredSystemLibraries)
endif()

# Example scripts (all platforms)
install(DIRECTORY scripts/
        DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/nuchat/scripts
        FILES_MATCHING PATTERN "*.py" PATTERN "*.lua" PATTERN "*.js")

# Uninstall target (convenience)
if(NOT TARGET uninstall)
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/cmake_uninstall.cmake.in"
        "${CMAKE_CURRENT_BINARY_DIR}/cmake_uninstall.cmake"
        IMMEDIATE @ONLY)
    add_custom_target(uninstall
        COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_BINARY_DIR}/cmake_uninstall.cmake)
endif()

# ── CPack (Installers) ──
set(CPACK_PACKAGE_NAME "NUchat")
set(CPACK_PACKAGE_VENDOR "lord3nd3r")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "NUchat - IRC Client")
set(CPACK_PACKAGE_VERSION_MAJOR "${PROJECT_VERSION_MAJOR}")
set(CPACK_PACKAGE_VERSION_MINOR "${PROJECT_VERSION_MINOR}")
set(CPACK_PACKAGE_VERSION_PATCH "${PROJECT_VERSION_PATCH}")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_SOURCE_DIR}/LICENSE")

if(WIN32)
    set(CPACK_GENERATOR "NSIS")
    set(CPACK_NSIS_DISPLAY_NAME "NUchat")
    set(CPACK_PACKAGE_INSTALL_DIRECTORY "NUchat")
    set(CPACK_NSIS_MUI_FINISHPAGE_RUN "nuchat.exe")
    set(CPACK_NSIS_URL_INFO_ABOUT "https://github.com/lord3nd3r/NUchat")
    set(CPACK_PACKAGE_FILE_NAME "NUchat_${PROJECT_VERSION}_Windows_x64")
endif()

# Linux: `cpack -G DEB` builds nuchat-<version>-<arch>.deb. Configure with
# -DCMAKE_INSTALL_PREFIX=/usr so the baked script path matches the package.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(CPACK_GENERATOR "DEB")
    set(CPACK_STRIP_FILES ON)
    set(CPACK_PACKAGE_CONTACT "lord3nd3r <lord3nd3r@gmail.com>")
    set(CPACK_DEBIAN_PACKAGE_NAME "nuchat")
    set(CPACK_DEBIAN_PACKAGE_MAINTAINER "lord3nd3r <lord3nd3r@gmail.com>")
    set(CPACK_DEBIAN_PACKAGE_SECTION "net")
    set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
    set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "https://github.com/lord3nd3r/NUchat")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Open-source IRC client")
    set(CPACK_DEBIAN_PACKAGE_DESCRIPTION "NUchat is a cross-platform IRC client built with Qt 6 and QML, with the
feel of HexChat: multiple networks, SSL/TLS, SASL, IRCv3, DCC, logging,
spell checking, themes, and Python, Lua and JavaScript scripting.")
    # Shared libraries (Qt, Lua, Python, Hunspell, QtKeychain) come from
    # dpkg-shlibdeps; the QML modules and platform plugins are loaded at
    # run time, so they are listed here.
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    set(CPACK_DEBIAN_PACKAGE_DEPENDS
        "qml6-module-qtquick, qml6-module-qtquick-controls, qml6-module-qtquick-templates, qml6-module-qtquick-layouts, qml6-module-qtquick-window, qml6-module-qtquick-dialogs, qml6-module-qtqml-workerscript, qml6-module-qt-labs-folderlistmodel, qt6-qpa-plugins")
    set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "qt6-wayland, hunspell-en-us | hunspell-dictionary")
    find_program(NUCHAT_DPKG dpkg)
    set(_nuchat_deb_arch "amd64")
    if(NUCHAT_DPKG)
        execute_process(COMMAND ${NUCHAT_DPKG} --print-architecture
                        OUTPUT_VARIABLE _nuchat_deb_arch_out
                        OUTPUT_STRIP_TRAILING_WHITESPACE
                        RESULT_VARIABLE _nuchat_dpkg_rc)
        if(_nuchat_dpkg_rc EQUAL 0 AND _nuchat_deb_arch_out)
            set(_nuchat_deb_arch "${_nuchat_deb_arch_out}")
        endif()
    endif()
    set(CPACK_DEBIAN_FILE_NAME "nuchat-${PROJECT_VERSION}-${_nuchat_deb_arch}.deb")
endif()

include(CPack)
