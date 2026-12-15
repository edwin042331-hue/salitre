cmake_minimum_required(VERSION 3.24)
project(salitre LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_library(salitre_core STATIC
  src/core/config.cpp
  src/core/reference_solver.cpp
  src/core/scenes.cpp)
target_include_directories(salitre_core PUBLIC src)
target_compile_options(salitre_core PRIVATE -Wall -Wextra -Wshadow -Werror)

if(EMSCRIPTEN)
  include(cmake/EmbedShaders.cmake)
  embed_shaders(salitre_shaders
    OUTPUT ${CMAKE_BINARY_DIR}/generated/shaders.hpp
    SOURCES shaders/common.wgsl shaders/link.wgsl shaders/cells.wgsl shaders/nodes.wgsl
            shaders/g2p.wgsl shaders/splat.wgsl shaders/composite.wgsl shaders/grains.wgsl)

  add_executable(salitre
    src/app/main.cpp
    src/gpu/context.cpp
    src/gpu/profiler.cpp
    src/gpu/renderer.cpp
    src/gpu/simulation.cpp)
  add_dependencies(salitre salitre_shaders)
  target_include_directories(salitre PRIVATE ${CMAKE_BINARY_DIR}/generated)
  target_compile_options(salitre PRIVATE --use-port=emdawnwebgpu -Wall -Wextra)
  target_link_libraries(salitre PRIVATE salitre_core)
  target_link_options(salitre PRIVATE
    --use-port=emdawnwebgpu
    -sALLOW_MEMORY_GROWTH
    -sMODULARIZE
    -sEXPORT_ES6
    -sEXPORT_NAME=createSalitre
    -sENVIRONMENT=web
    -sEXPORTED_RUNTIME_METHODS=UTF8ToString
    -sINVOKE_RUN=0
    --no-entry)
else()
  enable_testing()
  add_executable(physics_test tests/physics_test.cpp)
  target_include_directories(physics_test PRIVATE tests)
  target_link_libraries(physics_test PRIVATE salitre_core)
  add_test(NAME physics COMMAND physics_test)
endif()
