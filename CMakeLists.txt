cmake_minimum_required(VERSION 3.20)
project(OpenLightshot VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(OPENLIGHTSHOT_GDRIVE_CLIENT_ID "" CACHE STRING "Optional built-in Google OAuth Client ID")
set(OPENLIGHTSHOT_GDRIVE_CLIENT_SECRET "" CACHE STRING "Optional built-in Google OAuth Client Secret")

if(WIN32)
    if(MSVC)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()

    set(CORE_SOURCES
        src/win7_compat.cpp
        src/crypto_util.cpp
        src/json_util.cpp
        src/config.cpp
        src/http_client.cpp
        src/gdrive.cpp
        src/annotations.cpp
        src/capture.cpp
    )

    set(APP_SOURCES
        ${CORE_SOURCES}
        src/overlay.cpp
        src/upload_toast.cpp
        src/settings_dialog.cpp
        src/history_dialog.cpp
        src/app.cpp
        src/main.cpp
        src/resources.rc
    )

    set(COMMON_DEFINES
        UNICODE
        _UNICODE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        _WIN32_WINNT=0x0601
        WINVER=0x0601
        NTDDI_VERSION=0x06010000
        _CRT_SECURE_NO_WARNINGS
    )

    if(NOT "${OPENLIGHTSHOT_GDRIVE_CLIENT_ID}" STREQUAL "")
        list(APPEND COMMON_DEFINES "OPENLIGHTSHOT_DEFAULT_CLIENT_ID=\"${OPENLIGHTSHOT_GDRIVE_CLIENT_ID}\"")
    endif()
    if(NOT "${OPENLIGHTSHOT_GDRIVE_CLIENT_SECRET}" STREQUAL "")
        list(APPEND COMMON_DEFINES "OPENLIGHTSHOT_DEFAULT_CLIENT_SECRET=\"${OPENLIGHTSHOT_GDRIVE_CLIENT_SECRET}\"")
    endif()

    set(WIN32_SYSTEM_LIBS
        user32
        gdi32
        gdiplus
        shell32
        comdlg32
        comctl32
        advapi32
        ole32
        crypt32
        winhttp
        ws2_32
        shlwapi
        winspool
    )

    add_executable(OpenLightshot WIN32 ${APP_SOURCES})
    target_include_directories(OpenLightshot PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_definitions(OpenLightshot PRIVATE ${COMMON_DEFINES})
    target_link_libraries(OpenLightshot PRIVATE ${WIN32_SYSTEM_LIBS})

    if(MSVC)
        target_compile_options(OpenLightshot PRIVATE /utf-8 /W4 /permissive- /wd4100)
        target_link_options(OpenLightshot PRIVATE /SUBSYSTEM:WINDOWS,6.01 /MANIFEST:NO)
    endif()

    add_executable(OpenLightshotTests
        ${CORE_SOURCES}
        tests/test_core.cpp
    )
    target_include_directories(OpenLightshotTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_compile_definitions(OpenLightshotTests PRIVATE ${COMMON_DEFINES})
    target_link_libraries(OpenLightshotTests PRIVATE ${WIN32_SYSTEM_LIBS})

    if(MSVC)
        target_compile_options(OpenLightshotTests PRIVATE /utf-8 /W4 /permissive- /wd4100)
        target_link_options(OpenLightshotTests PRIVATE /SUBSYSTEM:CONSOLE,6.01)
    endif()
else()
    # Linux (Debian, Arch, etc.) & BSD (FreeBSD, OpenBSD, NetBSD)
    set(CMAKE_AUTOMOC ON)
    set(CMAKE_AUTORCC ON)

    find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets Network PrintSupport)
    find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets Network PrintSupport)

    set(POSIX_APP_SOURCES
        src/crypto_util.cpp
        src/json_util.cpp
        src/posix/posix_config.cpp
        src/posix/posix_gdrive.cpp
        src/posix/posix_overlay.cpp
        src/posix/posix_dialogs.cpp
        src/posix/posix_main.cpp
        src/posix/resources.qrc
    )

    add_executable(openlightshot ${POSIX_APP_SOURCES})
    target_include_directories(openlightshot PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(openlightshot PRIVATE
        Qt${QT_VERSION_MAJOR}::Widgets
        Qt${QT_VERSION_MAJOR}::Network
        Qt${QT_VERSION_MAJOR}::PrintSupport
    )
    if(NOT "${OPENLIGHTSHOT_GDRIVE_CLIENT_ID}" STREQUAL "")
        target_compile_definitions(openlightshot PRIVATE "OPENLIGHTSHOT_DEFAULT_CLIENT_ID=\"${OPENLIGHTSHOT_GDRIVE_CLIENT_ID}\"")
    endif()
    if(NOT "${OPENLIGHTSHOT_GDRIVE_CLIENT_SECRET}" STREQUAL "")
        target_compile_definitions(openlightshot PRIVATE "OPENLIGHTSHOT_DEFAULT_CLIENT_SECRET=\"${OPENLIGHTSHOT_GDRIVE_CLIENT_SECRET}\"")
    endif()

    add_executable(OpenLightshotTests
        src/crypto_util.cpp
        src/json_util.cpp
        tests/test_posix.cpp
    )
    target_include_directories(OpenLightshotTests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

    include(GNUInstallDirs)
    install(TARGETS openlightshot RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES packaging/linux/openlightshot.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES assets/openlightshot.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps)
    install(FILES LICENSE README.md DESTINATION ${CMAKE_INSTALL_DOCDIR})

    # CPack configuration for Debian (.deb) and portable (.tar.gz)
    set(CPACK_PACKAGE_NAME "openlightshot")
    set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
    set(CPACK_PACKAGE_CONTACT "OpenLightshot Contributors <said.1960.53.53.gemini@gmail.com>")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Open-source Lightshot clone with Google Drive public/private link sharing")
    set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/said19605353gemini-cell/OpenLightshot")
    set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
    set(CPACK_DEBIAN_PACKAGE_MAINTAINER "OpenLightshot Contributors")
    set(CPACK_DEBIAN_PACKAGE_SECTION "graphics")
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
    include(CPack)
endif()
