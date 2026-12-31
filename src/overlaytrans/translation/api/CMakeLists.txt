include(FetchContent)
FetchContent_Declare(overlaytrans_json
    URL https://raw.githubusercontent.com/nlohmann/json/v3.12.0/single_include/nlohmann/json.hpp
    URL_HASH SHA256=aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63
    DOWNLOAD_NO_EXTRACT TRUE
)
FetchContent_MakeAvailable(overlaytrans_json)

add_library(overlaytrans_api_translation STATIC ApiTranslator.cpp WinHttpTransport.cpp)
target_include_directories(overlaytrans_api_translation PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_include_directories(overlaytrans_api_translation SYSTEM PRIVATE ${overlaytrans_json_SOURCE_DIR})
target_compile_features(overlaytrans_api_translation PUBLIC cxx_std_20)
target_link_libraries(overlaytrans_api_translation PRIVATE winhttp)
if(MSVC)
    target_compile_options(overlaytrans_api_translation PRIVATE /W4 /utf-8)
endif()
