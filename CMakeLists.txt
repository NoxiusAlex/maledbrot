cmake_minimum_required(VERSION 3.16)
project(opengl_spirv_embed LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(OpenGL REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(GLFW REQUIRED glfw3)

include(FetchContent)

# ---- GLAD (FetchContent) ----
FetchContent_Declare(
  glad
  GIT_REPOSITORY https://github.com/Dav1dde/glad.git
  GIT_TAG v2.0.8
)
FetchContent_MakeAvailable(glad)
add_subdirectory(${glad_SOURCE_DIR}/cmake glad_cmake)
glad_add_library(glad_gl STATIC API gl:core=4.6)

# ---- glslangValidator нужен для сборки SPIR-V ----
find_program(GLSLANG_VALIDATOR glslangValidator REQUIRED)
message(STATUS "Found glslangValidator: ${GLSLANG_VALIDATOR}")

# ---- Пути ----
set(SHADERS_DIR ${CMAKE_SOURCE_DIR}/shaders)
set(GEN_DIR     ${CMAKE_BINARY_DIR}/generated)
file(MAKE_DIRECTORY ${GEN_DIR})

set(VS_GLSL ${SHADERS_DIR}/fullscreen.vert)
set(FS_GLSL ${SHADERS_DIR}/pixel.frag)

set(VS_SPV  ${GEN_DIR}/fullscreen.vert.spv)
set(FS_SPV  ${GEN_DIR}/pixel.frag.spv)

set(VS_CPP  ${GEN_DIR}/fullscreen_vert_spv.cpp)
set(FS_CPP  ${GEN_DIR}/pixel_frag_spv.cpp)

set(EMBED_SCRIPT ${CMAKE_SOURCE_DIR}/cmake/embed_spirv.cmake)

# ---- Компиляция GLSL -> SPIR-V (для OpenGL: ключ -G) ----
add_custom_command(
  OUTPUT ${VS_SPV}
  COMMAND ${GLSLANG_VALIDATOR} -G -o ${VS_SPV} ${VS_GLSL}
  DEPENDS ${VS_GLSL}
  COMMENT "Compiling ${VS_GLSL} -> SPIR-V"
  VERBATIM
)

add_custom_command(
  OUTPUT ${FS_SPV}
  COMMAND ${GLSLANG_VALIDATOR} -G -o ${FS_SPV} ${FS_GLSL}
  DEPENDS ${FS_GLSL}
  COMMENT "Compiling ${FS_GLSL} -> SPIR-V"
  VERBATIM
)

# ---- Вшивание SPIR-V в C++ (генерация .cpp с массивом байт) ----
add_custom_command(
  OUTPUT ${VS_CPP}
  COMMAND ${CMAKE_COMMAND}
          -DINPUT=${VS_SPV}
          -DOUTPUT=${VS_CPP}
          -DVAR=fullscreen_vert_spv
          -P ${EMBED_SCRIPT}
  DEPENDS ${VS_SPV} ${EMBED_SCRIPT}
  COMMENT "Embedding SPIR-V into ${VS_CPP}"
  VERBATIM
)

add_custom_command(
  OUTPUT ${FS_CPP}
  COMMAND ${CMAKE_COMMAND}
          -DINPUT=${FS_SPV}
          -DOUTPUT=${FS_CPP}
          -DVAR=pixel_frag_spv
          -P ${EMBED_SCRIPT}
  DEPENDS ${FS_SPV} ${EMBED_SCRIPT}
  COMMENT "Embedding SPIR-V into ${FS_CPP}"
  VERBATIM
)

add_custom_target(embedded_shaders ALL DEPENDS ${VS_CPP} ${FS_CPP})

# ---- Твой executable ----
add_executable(app_bin
  src/main.cpp
  ${VS_CPP}
  ${FS_CPP}
)

add_dependencies(app_bin embedded_shaders)

target_include_directories(app_bin PRIVATE
  ${GLFW_INCLUDE_DIRS}
  ${GEN_DIR}
  ${CMAKE_BINARY_DIR}/gladsources/glad_gl/include
)

target_compile_options(app_bin PRIVATE ${GLFW_CFLAGS_OTHER})

target_link_libraries(app_bin PRIVATE
  ${GLFW_LIBRARIES}
  glad_gl
)

set_target_properties(app_bin PROPERTIES RUNTIME_OUTPUT_NAME app.bin)

add_executable(app src/launcher.cpp)
add_dependencies(app app_bin)
