set(headers "${CMAKE_CURRENT_BINARY_DIR}/headers")
function(header name url sha)
  set(dst "${headers}/${name}")
  if(EXISTS "${dst}")
    file(SHA256 "${dst}" actual)
    if(actual STREQUAL sha)
      return()
    endif()
  endif()
  message(STATUS "Fetching ${name}")
  file(DOWNLOAD "https://raw.githubusercontent.com/${url}" "${dst}"
       TLS_VERIFY ON EXPECTED_HASH SHA256=${sha} TIMEOUT 90)
endfunction()

header(cgltf.h jkuhlmann/cgltf/v1.15/cgltf.h
  e378a21c084bf1f288bb799de827bb26906efb024255f1ecf1705ea13f11c6ec)
header(nlohmann/json.hpp nlohmann/json/v3.12.0/single_include/nlohmann/json.hpp
  aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63)
header(stb_image.h nothings/stb/6b5799bae8a1fe3792691ef4b72ae26434c3e799/stb_image.h
  dfc2aadda6295f67f677587773f25e5bf8c8ad427ed0db7c518525c91e72e020)
header(stb_image_write.h nothings/stb/6b5799bae8a1fe3792691ef4b72ae26434c3e799/stb_image_write.h
  5d89edc8bffd848f3e138b2a1dbec67aadbed591894bde16ade7c83dc233af9b)
header(glad/gl.h glfw/glfw/3.4/deps/glad/gl.h
  372d175f3d334c59357828f01893fb140605ded6a285bf2977dcb0b9ee3b39ea)
if(ANDROID)
  set(egl KhronosGroup/EGL-Registry/aa39a34729e6d20b0b982e279c351976a5c91075/api)
  header(EGL/egl.h ${egl}/EGL/egl.h a7c24c828bf2e1a4dfe6511b4f4812b948a285eb54787074015896976d4da076)
  header(EGL/eglplatform.h ${egl}/EGL/eglplatform.h 25b5391655effcf363a38fa00c3154f356a3eab3d35dc067847875513cf1e441)
  header(KHR/khrplatform.h ${egl}/KHR/khrplatform.h 7b1e01aaa7ad8f6fc34b5c7bdf79ebf5189bb09e2c4d2e79fc5d350623d11e83)
else()
  include(FetchContent)
  set(GLFW_BUILD_DOCS OFF)
  set(GLFW_BUILD_TESTS OFF)
  set(GLFW_BUILD_EXAMPLES OFF)
  set(GLFW_BUILD_WAYLAND OFF)
  FetchContent_Declare(glfw URL https://codeload.github.com/glfw/glfw/tar.gz/refs/tags/3.4
    URL_HASH SHA256=c038d34200234d071fae9345bc455e4a8f2f544ab60150765d7704e08f3dac01
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(glfw)
endif()
