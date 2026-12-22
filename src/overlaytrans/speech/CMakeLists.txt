include(FetchContent)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
set(CMAKE_POLICY_DEFAULT_CMP0077 NEW)

# Fresh upstream sources, never the archived submodule or its local patches.
set(BUILD_SHARED_LIBS OFF)
set(WHISPER_BUILD_TESTS OFF)
set(WHISPER_BUILD_EXAMPLES OFF)
set(WHISPER_BUILD_SERVER OFF)
set(WHISPER_CURL OFF)
set(GGML_NATIVE OFF)
set(GGML_LLAMAFILE OFF)
FetchContent_Declare(whisper
    URL https://codeload.github.com/ggml-org/whisper.cpp/tar.gz/refs/tags/v1.8.2
    URL_HASH SHA256=bcee25589bb8052d9e155369f6759a05729a2022d2a8085c1aa4345108523077
)
FetchContent_MakeAvailable(whisper)

add_library(overlaytrans_speech STATIC Transcribe.cpp)
target_include_directories(overlaytrans_speech PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_compile_features(overlaytrans_speech PUBLIC cxx_std_20)
target_link_libraries(overlaytrans_speech PRIVATE whisper)
if(MSVC)
    target_compile_options(overlaytrans_speech PRIVATE /W4 /utf-8)
endif()
