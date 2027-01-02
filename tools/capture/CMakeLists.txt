# streamer_gui_capture — headless, native-resolution UI screenshot tool (developer tooling; was gui/tools/capture in
# src_Streamer). Debug-only, Linux-only: needs FileAssetReader from vk_canvas_wayland, no compositor otherwise.
#
# gui_main.cc and streamer_app.cc are compiled HERE on purpose: this tool drives the real application rather than
# replicating it, so it compiles the real frame loop and the real AppView. That is what makes a capture evidence.
#
# Included from test_Streamer/CMakeLists.txt after add_subdirectory(src_linux_Streamer), so the cache variables
# (VK_CANVAS_DIR) and the global targets of the GUI (shaders, vk_canvas_*, app_shell, generate_ui_min_text_size)
# already exist. The executable lands next to streamer_gui (<build>/linux/gui) because FileAssetReader reads
# <exe dir>/assets/, which streamer_gui's build already filled (shaders, fonts).
# capture.hh/capture.cc of the canvas live in test_VulkanCanvas/capture (they are a test tool, not essential).
set(STREAMER_CAPTURE_HEADER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../test_VulkanCanvas/capture" CACHE PATH
    "test_VulkanCanvas/capture")
set(_gui_src "${STREAMER_LINUX_DIR}/gui/src")
set(_gui_bin "${CMAKE_BINARY_DIR}/linux/gui")

add_executable(streamer_gui_capture
    main.cc
    ${_gui_src}/gui_main.cc
    ${_gui_src}/streamer_app.cc
    ${_gui_src}/fonts.cc
    ${_gui_src}/library_view.cc
    ${_gui_src}/downloads_view.cc
    ${_gui_src}/signin_view.cc
    ${_gui_src}/table_apa.cc
    ${_gui_src}/views.cc
)
foreach(_cfg "" _DEBUG _RELEASE _RELWITHDEBINFO _MINSIZEREL)
    set_target_properties(streamer_gui_capture PROPERTIES RUNTIME_OUTPUT_DIRECTORY${_cfg} "${_gui_bin}")
endforeach()
# Same C++17 as src_Streamer (directory-scoped there); GCC would default to C++20 where u8string() breaks.
set_target_properties(streamer_gui_capture PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
add_dependencies(streamer_gui_capture gui_shared_shaders gui_compute_shaders gui_shaders generate_ui_min_text_size)
target_include_directories(streamer_gui_capture PRIVATE
    ${_gui_src}
    ${STREAMER_CAPTURE_HEADER_DIR}   # capture.hh (headless capture of the canvas)
    ${VK_CANVAS_DIR}/app_shell
)
# app_shell but NOT app_shell_wayland: the portable half supplies Host, AppView and FrameInputView, while the Wayland
# half also brings a main() of its own, which would collide with this tool's. vk_canvas_wayland stays for
# FileAssetReader — no compositor is contacted, only the filesystem.
target_link_libraries(streamer_gui_capture PRIVATE
    vk_canvas_engine vk_canvas_text vk_canvas_ui vk_canvas_wayland streamer_core app_shell
)


# The same tool built from the PHONE interface's sources (src_android_Streamer/gui/src), so the phone layout can be
# photographed headless on this machine at a phone's resolution: `streamer_gui_capture_phone --frame 720x1640 ...`.
# Only the drawing code is compiled; android_main.cc and the Android host stay out.
set(_phone_src "${STREAMER_ANDROID_DIR}/gui/src")
if(EXISTS "${_phone_src}/gui_main.cc")
    add_executable(streamer_gui_capture_phone
        main.cc
        ${_phone_src}/gui_main.cc
        ${_phone_src}/streamer_app.cc
        ${_phone_src}/fonts.cc
        ${_phone_src}/library_view.cc
        ${_phone_src}/downloads_view.cc
        ${_phone_src}/signin_view.cc
        ${_phone_src}/table_apa.cc
        ${_phone_src}/views.cc
    )
    foreach(_cfg "" _DEBUG _RELEASE _RELWITHDEBINFO _MINSIZEREL)
        set_target_properties(streamer_gui_capture_phone PROPERTIES RUNTIME_OUTPUT_DIRECTORY${_cfg} "${_gui_bin}")
    endforeach()
    set_target_properties(streamer_gui_capture_phone PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
    target_compile_definitions(streamer_gui_capture_phone PRIVATE STREAMER_CAPTURE_PHONE=1)
    add_dependencies(streamer_gui_capture_phone gui_shared_shaders gui_compute_shaders gui_shaders generate_ui_min_text_size)
    target_include_directories(streamer_gui_capture_phone PRIVATE
        ${_phone_src}
        ${STREAMER_CAPTURE_HEADER_DIR}
        ${VK_CANVAS_DIR}/app_shell
    )
    target_link_libraries(streamer_gui_capture_phone PRIVATE
        vk_canvas_engine vk_canvas_text vk_canvas_ui vk_canvas_wayland streamer_core app_shell
    )
endif()
