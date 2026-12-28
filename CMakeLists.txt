cmake_minimum_required(VERSION 3.16)
project(radiolog VERSION 0.1.2 LANGUAGES C CXX)

option(RADIOLOG_BUILD_APP "App com SDL2, OpenGL ES e ImGui" ON)
option(RADIOLOG_BUILD_TESTS "Testes no PC" ON)
option(RADIOLOG_SANITIZE "ASan + UBSan (host)" OFF)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
add_compile_definitions(_FILE_OFFSET_BITS=64 RADIOLOG_VERSION="${PROJECT_VERSION}")
if(RADIOLOG_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()
find_package(Threads REQUIRED)

# Fontes por GLOB: cada pacote de trabalho cria .cpp na sua pasta sem editar
# este arquivo. Pasta ainda vazia vira biblioteca INTERFACE.
function(radiolog_library name)
  file(GLOB sources CONFIGURE_DEPENDS ${ARGN})
  if(sources)
    add_library(${name} STATIC ${sources})
    target_compile_options(${name} PRIVATE -Wall -Wextra -ffunction-sections -fdata-sections)
    set(scope PUBLIC)
  else()
    add_library(${name} INTERFACE)
    set(scope INTERFACE)
  endif()
  target_include_directories(${name} ${scope} ${CMAKE_SOURCE_DIR}/src)
  set_property(GLOBAL PROPERTY ${name}_scope ${scope})
endfunction()
function(radiolog_link name)
  get_property(scope GLOBAL PROPERTY ${name}_scope)
  target_link_libraries(${name} ${scope} ${ARGN})
endfunction()

# Codigo de terceiros, versoes em third_party/VERSIONS.md.
add_library(radiolog_vendor INTERFACE)
target_include_directories(radiolog_vendor SYSTEM INTERFACE
  third_party/nlohmann third_party/dr_libs third_party/sonic third_party/doctest)

# --- Sem GUI, sem SDL ---
radiolog_library(radiolog_core src/core/*.cpp)
# stdc++fs: o std::filesystem da libstdc++ 8 (sysroot) fica fora da libstdc++.
radiolog_link(radiolog_core radiolog_vendor Threads::Threads $<$<BOOL:${CMAKE_CROSSCOMPILING}>:stdc++fs>)
radiolog_library(radiolog_audio src/audio/*.cpp third_party/sonic/sonic.c)
radiolog_link(radiolog_audio radiolog_core m)
# Codigo de terceiros: sem avisos.
set_source_files_properties(third_party/sonic/sonic.c PROPERTIES COMPILE_OPTIONS -w)
radiolog_library(radiolog_input src/platform/input*.cpp)
radiolog_link(radiolog_input radiolog_core)

# Todo header compila sozinho, mesmo antes de existir implementacao.
file(GLOB_RECURSE headers RELATIVE ${CMAKE_SOURCE_DIR}/src CONFIGURE_DEPENDS src/*.h)
set(checks)
foreach(header ${headers})
  # Cabecalhos internos *_sdl.h e *_imgui.h dependem de terceiros.
  if(NOT header MATCHES "_(sdl|imgui)\\.h$")
    string(MAKE_C_IDENTIFIER ${header} id)
    file(GENERATE OUTPUT ${CMAKE_BINARY_DIR}/header_check/${id}.cpp CONTENT "#include \"${header}\"\n#include \"${header}\"\n")
    list(APPEND checks ${CMAKE_BINARY_DIR}/header_check/${id}.cpp)
  endif()
endforeach()
add_library(radiolog_header_check OBJECT ${checks})
target_include_directories(radiolog_header_check PRIVATE src third_party/nlohmann)
target_compile_options(radiolog_header_check PRIVATE -Wall -Wextra)

# --- App ---
if(RADIOLOG_BUILD_APP)
  if(NOT EXISTS ${CMAKE_SOURCE_DIR}/third_party/imgui/imgui.cpp)
    message(FATAL_ERROR "third_party/imgui ausente (veja third_party/VERSIONS.md) ou use -DRADIOLOG_BUILD_APP=OFF")
  endif()
  find_path(SDL2_INCLUDE_DIR SDL.h PATH_SUFFIXES SDL2 REQUIRED)
  find_library(SDL2_LIBRARY NAMES SDL2-2.0 SDL2 REQUIRED)
  find_library(GLES_LIBRARY NAMES GLESv2 REQUIRED)

  file(GLOB imgui_sources third_party/imgui/imgui*.cpp)
  list(FILTER imgui_sources EXCLUDE REGEX "imgui_demo\\.cpp$")
  add_library(radiolog_imgui STATIC ${imgui_sources}
    third_party/imgui/backends/imgui_impl_sdl2.cpp third_party/imgui/backends/imgui_impl_opengl3.cpp)
  target_include_directories(radiolog_imgui SYSTEM PUBLIC third_party/imgui third_party/imgui/backends third_party/stb ${SDL2_INCLUDE_DIR})
  target_compile_definitions(radiolog_imgui PUBLIC IMGUI_IMPL_OPENGL_ES3 IMGUI_DISABLE_DEMO_WINDOWS)
  target_link_libraries(radiolog_imgui PUBLIC ${SDL2_LIBRARY} ${GLES_LIBRARY} ${CMAKE_DL_LIBS})

  file(GLOB app_sources CONFIGURE_DEPENDS src/main.cpp src/platform/*.cpp src/ui/*.cpp src/ui/screens/*.cpp)
  list(FILTER app_sources EXCLUDE REGEX "/platform/input[^/]*\\.cpp$")
  # Sem src/main.cpp (antes do WP5) o app e o esqueleto de janela do WP0.
  if(NOT EXISTS ${CMAKE_SOURCE_DIR}/src/main.cpp)
    list(APPEND app_sources cmake/smoke_main.cpp)
  endif()
  add_executable(radiolog ${app_sources})
  target_compile_options(radiolog PRIVATE -Wall -Wextra)
  target_link_libraries(radiolog PRIVATE radiolog_audio radiolog_input radiolog_imgui)
  if(CMAKE_CROSSCOMPILING)
    target_link_options(radiolog PRIVATE -Wl,--gc-sections -Wl,-z,relro,-z,now)
  endif()
endif()

# --- Testes: um executavel por tests/test_*.cpp ---
if(RADIOLOG_BUILD_TESTS)
  enable_testing()
  find_program(PYTHON3 python3)
  if(PYTHON3)
    add_test(NAME fixtures_integrity COMMAND ${PYTHON3} -B ${CMAKE_SOURCE_DIR}/tools/make-fixtures.py --check)
  endif()
  find_program(BASH bash)
  if(BASH)
    add_test(NAME package_scripts COMMAND ${BASH} ${CMAKE_SOURCE_DIR}/tests/package_scripts.sh ${CMAKE_SOURCE_DIR})
  endif()
  file(GLOB test_sources CONFIGURE_DEPENDS tests/test_*.cpp)
  foreach(source ${test_sources})
    get_filename_component(name ${source} NAME_WE)
    add_executable(${name} ${source})
    target_compile_definitions(${name} PRIVATE DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
      RADIOLOG_FIXTURES="${CMAKE_SOURCE_DIR}/tests/fixtures")
    target_link_libraries(${name} PRIVATE radiolog_audio radiolog_input)
    add_test(NAME ${name} COMMAND ${name})
  endforeach()
endif()
