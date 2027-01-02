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
  # A few attempts: hosted CI networks sometimes drop a TLS connection.
  foreach(attempt 1 2 3 4)
    file(DOWNLOAD "https://raw.githubusercontent.com/${url}" "${dst}.part"
         TLS_VERIFY ON TIMEOUT 90 STATUS status)
    list(GET status 0 code)
    if(code EQUAL 0)
      file(SHA256 "${dst}.part" actual)
      if(actual STREQUAL sha)
        file(RENAME "${dst}.part" "${dst}")
        return()
      endif()
      message(FATAL_ERROR "${name}: SHA-256 mismatch (got ${actual})")
    endif()
    message(STATUS "Fetching ${name} failed (${status}), attempt ${attempt}")
    execute_process(COMMAND ${CMAKE_COMMAND} -E sleep 5)
  endforeach()
  message(FATAL_ERROR "cannot download ${name}: ${status}")
endfunction()

header(cgltf.h jkuhlmann/cgltf/v1.15/cgltf.h
  e378a21c084bf1f288bb799de827bb26906efb024255f1ecf1705ea13f11c6ec)
header(nlohmann/json.hpp nlohmann/json/v3.12.0/single_include/nlohmann/json.hpp
  aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63)
header(stb_image.h nothings/stb/6b5799bae8a1fe3792691ef4b72ae26434c3e799/stb_image.h
  dfc2aadda6295f67f677587773f25e5bf8c8ad427ed0db7c518525c91e72e020)
header(stb_image_write.h nothings/stb/6b5799bae8a1fe3792691ef4b72ae26434c3e799/stb_image_write.h
  5d89edc8bffd848f3e138b2a1dbec67aadbed591894bde16ade7c83dc233af9b)
header(miniaudio.h mackron/miniaudio/0.11.22/miniaudio.h
  9019743287e443c55e5737a7297f38e5e358561701d6db2d905afb114390c410)
header(stb_vorbis.c nothings/stb/6b5799bae8a1fe3792691ef4b72ae26434c3e799/stb_vorbis.c
  97a8febc738e6a29fafc8d8bc557c7f17ad3db7ba6544485f59395cc6008b764)
header(nanosvg.h memononen/nanosvg/239e102ec2c691f2902e20ace2ed36ee4a35cfe6/src/nanosvg.h
  e34fd5d084be106cea972d19ce5d27fd96d17ba89f8d06bdceee058420c8b2b0)
header(nanosvgrast.h memononen/nanosvg/239e102ec2c691f2902e20ace2ed36ee4a35cfe6/src/nanosvgrast.h
  79a9c5f4db19debf9f3a648a1589e96d92854f245a5cb4f3d823f263785234d8)
header(stb_truetype.h nothings/stb/6b5799bae8a1fe3792691ef4b72ae26434c3e799/stb_truetype.h
  428cfe93520f2aed5e413a220b0db5bba5b17e2ebe5a64e4a8efa9eeeb67ec5f)
# HUD fonts (SIL Open Font License 1.1, see licenses/fonts), embedded as byte arrays.
set(fonts google/fonts/d50d12f162efc7bde4ce60f64b03949c56c9f317/ofl)
header(fonts/Rubik.ttf ${fonts}/rubik/Rubik%5Bwght%5D.ttf
  1b3a7437ba2af80e465e773ed60c5036d1ba6ace492d89046dbcf18fb31e4e88)
header(fonts/RussoOne.ttf ${fonts}/russoone/RussoOne-Regular.ttf
  bc0abcc660bd8b7ad3000ecb2898a27c58a29a50f7ec81652fa12e75148d09df)
function(embed name file)
  set(out "${headers}/fonts/${name}.inc")
  if(NOT EXISTS "${out}" OR "${file}" IS_NEWER_THAN "${out}")
    file(READ "${file}" hex HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," hex "${hex}")
    file(WRITE "${out}" "${hex}")
  endif()
endfunction()
embed(rubik "${headers}/fonts/Rubik.ttf")
embed(russo "${headers}/fonts/RussoOne.ttf")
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

# Jolt Physics: single-threaded use, cross-platform deterministic, portable SIMD.
include(FetchContent)
set(CROSS_PLATFORM_DETERMINISTIC ON CACHE BOOL "" FORCE)
set(OVERRIDE_CXX_FLAGS OFF CACHE BOOL "" FORCE)
set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE BOOL "" FORCE)
set(FLOATING_POINT_EXCEPTIONS_ENABLED OFF CACHE BOOL "" FORCE)
set(CPP_EXCEPTIONS_ENABLED ON CACHE BOOL "" FORCE)
set(CPP_RTTI_ENABLED ON CACHE BOOL "" FORCE)
set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
set(ENABLE_OBJECT_STREAM OFF CACHE BOOL "" FORCE)
set(ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
set(PROFILER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
set(USE_STATIC_MSVC_RUNTIME_LIBRARY OFF CACHE BOOL "" FORCE)
set(GENERATE_DEBUG_SYMBOLS OFF CACHE BOOL "" FORCE)
foreach(feature USE_AVX USE_AVX2 USE_AVX512 USE_LZCNT USE_TZCNT USE_F16C USE_FMADD)
  set(${feature} OFF CACHE BOOL "" FORCE)
endforeach()
foreach(target TARGET_UNIT_TESTS TARGET_HELLO_WORLD TARGET_PERFORMANCE_TEST TARGET_SAMPLES TARGET_VIEWER)
  set(${target} OFF CACHE BOOL "" FORCE)
endforeach()
FetchContent_Declare(jolt URL https://codeload.github.com/jrouwe/JoltPhysics/tar.gz/refs/tags/v5.3.0
  URL_HASH SHA256=e7f9621e480646c434150e1fbe3a9410f4ec4b04ffe54791e0678326b741b918
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE SOURCE_SUBDIR Build)
FetchContent_MakeAvailable(jolt)
if(NOT MSVC)
  # Jolt downcasts ShapeFilter wrappers with static_cast, which UBSan's vptr check
  # reports; keep every other check for Jolt and all checks for Rylvo itself.
  target_compile_options(Jolt PRIVATE -fno-sanitize=vptr)
endif()
