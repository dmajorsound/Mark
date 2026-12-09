# mark-sense: the language model helper for MARK's speech sense and grammar check (see mark_sense.cpp).
# Its own project, built apart from MARK: llama.cpp and whisper.cpp each bring a copy of ggml.
#   cmake -S tools/sense -B sense -DLLAMA_SRC=<llama.cpp source at LLAMA_COMMIT> -DCMAKE_BUILD_TYPE=Release
cmake_minimum_required(VERSION 3.22)
project(mark_sense LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(LLAMA_SRC "" CACHE PATH "llama.cpp source")
if(NOT LLAMA_SRC)
  message(FATAL_ERROR "set LLAMA_SRC to the llama.cpp source folder")
endif()
# static, no tools/examples/server/curl; generic CPU code so one build serves every Mac
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_SERVER OFF CACHE BOOL "" FORCE)
set(LLAMA_CURL OFF CACHE BOOL "" FORCE)
set(LLAMA_OPENSSL OFF CACHE BOOL "" FORCE)
set(GGML_NATIVE OFF CACHE BOOL "" FORCE)
add_subdirectory("${LLAMA_SRC}" llama EXCLUDE_FROM_ALL)
add_executable(mark-sense mark_sense.cpp)
target_link_libraries(mark-sense PRIVATE llama)
