# Source directory for NUchat

# core library containing IRC logic and utility classes
set(CORE_SRC
    IrcConnection.cpp
    IRCConnectionManager.cpp
    CommandTable.cpp
    DccManager.cpp
    MessageParser.cpp
    PluginManager.cpp
    Settings.cpp
    SecretStore.cpp
    CredentialRedactor.cpp
    Logger.cpp
    UserPaths.cpp
    IrcIdentity.cpp
    SpellDict.cpp
    NotificationManager.cpp
    ThemeManager.cpp
    ServerChannelModel.cpp
    MessageModel.cpp
    ScriptManager.cpp
    ScriptDispatch.cpp
    ImageDownloader.cpp
    NetSafety.cpp
    SaslScram.cpp
    IrcCodec.cpp
    IdentServer.cpp
    DccChat.cpp
)

set(CORE_HEADERS
    IrcConnection.h
    IRCConnectionManager.h
    DccManager.h
    MessageParser.h
    PluginInterface.h
    PluginManager.h
    Settings.h
    SecretStore.h
    CredentialRedactor.h
    Logger.h
    UserPaths.h
    IrcIdentity.h
    SpellDict.h
    NotificationManager.h
    ThemeManager.h
    ServerChannelModel.h
    MessageModel.h
    ScriptManager.h
    ScriptDispatch.h
    ImageDownloader.h
    NetSafety.h
    SaslScram.h
    IrcCodec.h
    IdentServer.h
    DccChat.h
)

include(FindPkgConfig)
pkg_check_modules(HUNSPELL IMPORTED_TARGET hunspell)
if(NOT HUNSPELL_FOUND)
    message(WARNING "hunspell library not found; spell checking disabled.")
else()
    list(APPEND CORE_SRC SpellChecker.cpp SpellHighlighter.cpp)
    list(APPEND CORE_HEADERS SpellChecker.h SpellHighlighter.h)
endif()

# Python scripting engine (optional, requires Python3 dev)
if(Python3_FOUND)
    list(APPEND CORE_SRC PythonScriptEngine.cpp)
    list(APPEND CORE_HEADERS PythonScriptEngine.h)
endif()

# Lua scripting engine (optional, requires Lua 5.4 dev)
if(LUA_FOUND)
    list(APPEND CORE_SRC LuaScriptEngine.cpp)
    list(APPEND CORE_HEADERS LuaScriptEngine.h LuaAlloc.h)
endif()

# include qml and theme resources
set(nuchatcore_RESOURCE_FILES resources.qrc)
qt6_add_resources(nuchatcore_resources ${nuchatcore_RESOURCE_FILES})

add_library(nuchatcore STATIC ${CORE_SRC} ${CORE_HEADERS} ${nuchatcore_resources})

target_link_libraries(nuchatcore PRIVATE
    Qt6::Core
    Qt6::Network
    Qt6::Concurrent
    Qt6::Gui
    Qt6::Widgets
    Qt6::Quick
)

if(HUNSPELL_FOUND)
    target_link_libraries(nuchatcore PRIVATE PkgConfig::HUNSPELL)
    target_compile_definitions(nuchatcore PUBLIC HAVE_HUNSPELL=1)
endif()

# PUBLIC feature macros: main.cpp is a separate target and branches on these.
# Publishing them from the library keeps the executable (and the tests) on the
# same feature set the library was compiled with.
if(Python3_FOUND)
    target_include_directories(nuchatcore PRIVATE ${Python3_INCLUDE_DIRS})
    target_link_libraries(nuchatcore PRIVATE ${Python3_LIBRARIES})
    target_compile_definitions(nuchatcore PUBLIC HAVE_PYTHON=1)
endif()

if(LUA_FOUND)
    target_include_directories(nuchatcore PRIVATE ${LUA_INCLUDE_DIRS})
    target_link_libraries(nuchatcore PRIVATE ${LUA_LIBRARIES})
    target_compile_definitions(nuchatcore PUBLIC HAVE_LUA=1)
endif()

# Optional OS keychain (libsecret / Keychain / Credential Manager). Without it,
# passwords remain in NUchat.conf. See the README.
# CI/release builds pass -DNUCHAT_REQUIRE_KEYCHAIN=ON so a missing QtKeychain
# fails the build instead of silently shipping a plaintext-password binary.
option(NUCHAT_REQUIRE_KEYCHAIN "Fail configuration if QtKeychain is not found" OFF)
if(NUCHAT_REQUIRE_KEYCHAIN)
    find_package(Qt6Keychain REQUIRED)
else()
    find_package(Qt6Keychain QUIET)
endif()
if(Qt6Keychain_FOUND)
    message(STATUS "Qt6Keychain found — passwords will be stored in the OS keychain")
    target_link_libraries(nuchatcore PRIVATE Qt6Keychain::Qt6Keychain)
    target_compile_definitions(nuchatcore PRIVATE HAVE_QTKEYCHAIN=1)
else()
    message(WARNING
        "Qt6Keychain not found. Server, SASL, NickServ, ZNC, and proxy passwords "
        "will be stored as plaintext in NUchat.conf. Install QtKeychain "
        "(Debian/Ubuntu: qtkeychain-qt6-dev) and reconfigure to enable the OS keychain.")
endif()

target_compile_definitions(nuchatcore PRIVATE QT_DEPRECATED_WARNINGS)
# Baked paths so a dev build finds in-tree scripts and an install finds
# lib/<prefix>/nuchat/plugins and share/nuchat/scripts. Missing dirs are skipped.
target_compile_definitions(nuchatcore PRIVATE
    "NUCHAT_SOURCE_SCRIPTS_DIR=\"${CMAKE_SOURCE_DIR}/scripts\""
    "NUCHAT_INSTALL_SCRIPTS_DIR=\"${CMAKE_INSTALL_FULL_DATAROOTDIR}/nuchat/scripts\""
    "NUCHAT_PLUGIN_INSTALL_DIR=\"${CMAKE_INSTALL_FULL_LIBDIR}/nuchat/plugins\""
)

if(WIN32)
    target_compile_definitions(nuchatcore PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS WIN32_LEAN_AND_MEAN)
endif()

# Version.h is generated from PROJECT_VERSION (top-level CMakeLists.txt).
configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/Version.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/Version.h
    @ONLY
)

target_include_directories(nuchatcore PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_BINARY_DIR}
)

# ── Main executable ──
# Use WIN32 subsystem on Windows (no console window) and a proper macOS bundle.
if(WIN32)
    add_executable(nuchat WIN32 main.cpp)
elseif(APPLE)
    add_executable(nuchat MACOSX_BUNDLE main.cpp)
    set_target_properties(nuchat PROPERTIES
        MACOSX_BUNDLE_GUI_IDENTIFIER  "dev.nuchat.NUchat"
        MACOSX_BUNDLE_BUNDLE_VERSION  "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_BUNDLE_NAME     "NUchat"
        MACOSX_BUNDLE_COPYRIGHT       "GPL-3.0"
    )
else()
    add_executable(nuchat main.cpp)
endif()

target_link_libraries(nuchat PRIVATE nuchatcore Qt6::Gui Qt6::Widgets Qt6::Quick Qt6::QuickControls2)

if(WIN32)
    target_compile_definitions(nuchat PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS WIN32_LEAN_AND_MEAN)
    target_link_libraries(nuchat PRIVATE ws2_32)
endif()

# ── Qt deployment helpers ──

# Windows: run windeployqt after build to gather Qt DLLs next to the .exe
if(WIN32)
    find_program(WINDEPLOYQT NAMES windeployqt HINTS "${Qt6_DIR}/../../../bin")
    if(WINDEPLOYQT)
        # Run windeployqt at build time so Qt DLLs are available when launching from the build tree.
        add_custom_command(TARGET nuchat POST_BUILD
            COMMAND "${WINDEPLOYQT}"
                --qmldir "${CMAKE_SOURCE_DIR}/qml"
                --no-translations
                "$<TARGET_FILE:nuchat>"
            COMMENT "Running windeployqt..."
            VERBATIM)
        # Install-time deployment is handled in the root CMakeLists.txt with full error handling.
    endif()
endif()

# macOS: run macdeployqt manually or package step, removed auto POST_BUILD to avoid CI failures
if(APPLE)
    find_program(MACDEPLOYQT NAMES macdeployqt HINTS "${Qt6_DIR}/../../../bin")
endif()

# Install the binary (Linux / BSD)
if(NOT WIN32 AND NOT APPLE)
    install(TARGETS nuchat RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
