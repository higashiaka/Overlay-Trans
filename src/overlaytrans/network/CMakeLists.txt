include(FetchContent)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
FetchContent_Declare(httplib
    URL https://raw.githubusercontent.com/yhirose/cpp-httplib/v0.70.0/httplib.h
    URL_HASH SHA256=afeedaf2711c84793bfd09c9a20abf1b67747163f9b0be72f860e93de8ddba55
    DOWNLOAD_NO_EXTRACT TRUE
)
FetchContent_MakeAvailable(httplib)
add_library(overlaytrans_network STATIC SubtitleServer.cpp LivePipeline.cpp BrowserLink.cpp)
target_include_directories(overlaytrans_network PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_include_directories(overlaytrans_network SYSTEM PRIVATE ${httplib_SOURCE_DIR})
target_compile_features(overlaytrans_network PUBLIC cxx_std_20)
target_link_libraries(overlaytrans_network PRIVATE overlaytrans_subtitle overlaytrans_audio ws2_32 bcrypt crypt32 advapi32)
if(MSVC)
    target_compile_options(overlaytrans_network PRIVATE /W4 /utf-8)
endif()
