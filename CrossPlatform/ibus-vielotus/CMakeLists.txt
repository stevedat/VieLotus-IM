cmake_minimum_required(VERSION 3.16)
project(ibus-vielotus VERSION 2.1.8 LANGUAGES C)

find_package(PkgConfig REQUIRED)
pkg_check_modules(IBUS REQUIRED ibus-1.0>=1.5.0)
pkg_check_modules(GLIB REQUIRED glib-2.0 gobject-2.0 gio-2.0)

if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
    set(CMAKE_INSTALL_PREFIX "/usr" CACHE PATH "Default system install prefix for IBus component" FORCE)
endif()

include(GNUInstallDirs)
# Path to VieLotusCAPI header and library
set(VIELOTUS_CAPI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../Sources/VieLotusCAPI")
set(VIELOTUS_CAPI_INCLUDE_DIR "${VIELOTUS_CAPI_DIR}/include")

if(NOT DEFINED VIELOTUS_LIB_PATH)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../.build/release/libVieLotusCAPI.so")
        set(VIELOTUS_LIB_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../../.build/release/libVieLotusCAPI.so")
    else()
        file(GLOB_RECURSE CANDIDATE_SO "${CMAKE_CURRENT_SOURCE_DIR}/../../.build/*/libVieLotusCAPI.so")
        if(CANDIDATE_SO)
            list(GET CANDIDATE_SO 0 VIELOTUS_LIB_PATH)
        elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../dist/linux/libVieLotusCAPI.so")
            set(VIELOTUS_LIB_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../../dist/linux/libVieLotusCAPI.so")
        else()
            set(VIELOTUS_LIB_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../../.build/release/libVieLotusCAPI.so")
        endif()
    endif()
endif()

get_filename_component(VIELOTUS_LIB_DIR "${VIELOTUS_LIB_PATH}" DIRECTORY)
set(VIELOTUS_RPATH_LINK_FLAGS "-Wl,-rpath-link,${VIELOTUS_LIB_DIR}")
if(EXISTS "${VIELOTUS_LIB_DIR}/swift-runtime")
    list(APPEND VIELOTUS_RPATH_LINK_FLAGS "-Wl,-rpath-link,${VIELOTUS_LIB_DIR}/swift-runtime")
endif()
if(EXISTS "/usr/lib/swift/linux")
    list(APPEND VIELOTUS_RPATH_LINK_FLAGS "-Wl,-rpath-link,/usr/lib/swift/linux")
endif()

include_directories(
    ${IBUS_INCLUDE_DIRS}
    ${GLIB_INCLUDE_DIRS}
    ${VIELOTUS_CAPI_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../capi-native/include
    ${CMAKE_CURRENT_SOURCE_DIR}/../common
)

add_executable(ibus-engine-vielotus src/main.c)

target_link_libraries(ibus-engine-vielotus
    ${IBUS_LIBRARIES}
    ${GLIB_LIBRARIES}
    "${VIELOTUS_LIB_PATH}"
    ${VIELOTUS_RPATH_LINK_FLAGS}
    "-Wl,--no-undefined"
)

target_compile_options(ibus-engine-vielotus PRIVATE
    ${IBUS_CFLAGS_OTHER}
    ${GLIB_CFLAGS_OTHER}
    -Wall
    -Wextra
)

# Configure component XML (default to /usr/lib/ibus on Debian/Ubuntu or CMAKE_INSTALL_FULL_LIBEXECDIR)
if(NOT DEFINED LIBEXECDIR)
    if(EXISTS "/usr/lib/ibus")
        set(LIBEXECDIR "/usr/lib/ibus")
    else()
        set(LIBEXECDIR "${CMAKE_INSTALL_FULL_LIBEXECDIR}")
    endif()
endif()
configure_file(
    vielotus.xml.in
    ${CMAKE_CURRENT_BINARY_DIR}/vielotus.xml
    @ONLY
)

# Installation paths
install(TARGETS ibus-engine-vielotus DESTINATION ${CMAKE_INSTALL_LIBEXECDIR})
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/vielotus.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/ibus/component)

foreach(_icon_sz IN ITEMS 16x16 24x24 32x32 48x48 64x64 128x128 256x256 512x512)
    set(_icon_src "${CMAKE_CURRENT_SOURCE_DIR}/../linux-icons/hicolor_${_icon_sz}_apps/vielotus.png")
    if(EXISTS "${_icon_src}")
        install(FILES "${_icon_src}"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/${_icon_sz}/apps"
            RENAME "ibus-vielotus.png"
        )
    endif()
endforeach()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../Resources/typing-modes.yml")
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/../../Resources/typing-modes.yml"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/ibus-vielotus"
    )
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../Sources/VieLotusCore/Resources/typing-modes.yml")
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/../../Sources/VieLotusCore/Resources/typing-modes.yml"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/ibus-vielotus"
    )
endif()
