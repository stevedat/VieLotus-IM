cmake_minimum_required(VERSION 3.16)
project(fcitx5-vielotus VERSION 2.0.13 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(ECM 1.0.0 REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH} "${CMAKE_CURRENT_SOURCE_DIR}/cmake" ${CMAKE_MODULE_PATH})

find_package(Fcitx5Core 5.0.0 REQUIRED)
find_package(Fcitx5Config 5.0.0 REQUIRED)
find_package(Fcitx5Module REQUIRED COMPONENTS QuickPhrase)

include(GNUInstallDirs)
include(FeatureSummary)
# Path to VieLotusCAPI C header and built library
set(VIELOTUS_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../Sources/VieLotusCAPI/include")

if(WIN32)
    set(VIELOTUS_LIB_FILENAME "VieLotusCAPI.lib")
else()
    set(VIELOTUS_LIB_FILENAME "libVieLotusCAPI.so")
endif()

if(NOT DEFINED VIELOTUS_LIB_PATH)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../.build/release/${VIELOTUS_LIB_FILENAME}")
        set(VIELOTUS_LIB_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../../.build/release/${VIELOTUS_LIB_FILENAME}")
    else()
        file(GLOB_RECURSE CANDIDATE_SO "${CMAKE_CURRENT_SOURCE_DIR}/../../.build/*/${VIELOTUS_LIB_FILENAME}")
        if(CANDIDATE_SO)
            list(GET CANDIDATE_SO 0 VIELOTUS_LIB_PATH)
        elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../dist/linux/${VIELOTUS_LIB_FILENAME}")
            set(VIELOTUS_LIB_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../../dist/linux/${VIELOTUS_LIB_FILENAME}")
        else()
            set(VIELOTUS_LIB_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../../.build/release/${VIELOTUS_LIB_FILENAME}")
        endif()
    endif()
endif()

message(STATUS "Using VieLotus library: ${VIELOTUS_LIB_PATH}")
get_filename_component(VIELOTUS_LIB_DIR "${VIELOTUS_LIB_PATH}" DIRECTORY)
set(VIELOTUS_RPATH_LINK_FLAGS "-Wl,-rpath-link,${VIELOTUS_LIB_DIR}")
if(EXISTS "${VIELOTUS_LIB_DIR}/swift-runtime")
    list(APPEND VIELOTUS_RPATH_LINK_FLAGS "-Wl,-rpath-link,${VIELOTUS_LIB_DIR}/swift-runtime")
endif()
if(EXISTS "/usr/lib/swift/linux")
    list(APPEND VIELOTUS_RPATH_LINK_FLAGS "-Wl,-rpath-link,/usr/lib/swift/linux")
endif()

include_directories(
    ${VIELOTUS_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../capi-native/include
    ${CMAKE_CURRENT_SOURCE_DIR}/../common
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

add_library(vielotus-addon MODULE
    src/vielotus_engine.cpp
)

target_link_libraries(vielotus-addon PRIVATE
    Fcitx5::Core
    Fcitx5::Config
    "${VIELOTUS_LIB_PATH}"
    ${VIELOTUS_RPATH_LINK_FLAGS}
    "-Wl,--no-undefined"
)

set_target_properties(vielotus-addon PROPERTIES
    PREFIX ""
    OUTPUT_NAME "vielotus"
)

# Install addon & inputmethod configuration metadata
configure_file(vielotus.conf.in vielotus.conf @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/vielotus.conf" DESTINATION "${FCITX_INSTALL_PKGDATADIR}/addon")
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/vielotus-telex.conf"
    "${CMAKE_CURRENT_SOURCE_DIR}/vielotus-vni.conf"
    DESTINATION "${FCITX_INSTALL_PKGDATADIR}/inputmethod"
)
install(TARGETS vielotus-addon DESTINATION "${FCITX_INSTALL_LIBDIR}/fcitx5")

foreach(_icon_sz IN ITEMS 16x16 24x24 32x32 48x48 64x64 128x128 256x256 512x512)
    set(_icon_src "${CMAKE_CURRENT_SOURCE_DIR}/../linux-icons/hicolor_${_icon_sz}_apps/vielotus.png")
    if(EXISTS "${_icon_src}")
        install(FILES "${_icon_src}"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/${_icon_sz}/apps"
            RENAME "fcitx-vielotus.png"
        )
    endif()
endforeach()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../Resources/typing-modes.yml")
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/../../Resources/typing-modes.yml"
        DESTINATION "${FCITX_INSTALL_PKGDATADIR}/vielotus"
    )
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../../Sources/VieLotusCore/Resources/typing-modes.yml")
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/../../Sources/VieLotusCore/Resources/typing-modes.yml"
        DESTINATION "${FCITX_INSTALL_PKGDATADIR}/vielotus"
    )
endif()
