cmake_minimum_required(VERSION 3.21)
project(OverlayTrans VERSION 0.5.4 LANGUAGES C CXX)
add_subdirectory(src/overlaytrans/command/extension)

option(OVERLAYTRANS_ENABLE_SPEECH "Build speech recognition with whisper.cpp" ON)
option(OVERLAYTRANS_ENABLE_API_TRANSLATION "Build Windows external translation providers" ${WIN32})
if(OVERLAYTRANS_ENABLE_API_TRANSLATION)
    if(NOT WIN32)
        message(FATAL_ERROR "External translation providers currently require Windows")
    endif()
    add_subdirectory(src/overlaytrans/translation/api)
endif()
if(OVERLAYTRANS_ENABLE_SPEECH)
    add_subdirectory(src/overlaytrans/speech)
endif()

add_library(overlaytrans_audio STATIC
    src/overlaytrans/audio/WavInput.cpp
    src/overlaytrans/audio/SpeechBuffer.cpp)
target_include_directories(overlaytrans_audio PUBLIC src)
target_compile_features(overlaytrans_audio PUBLIC cxx_std_20)
set_target_properties(overlaytrans_audio PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(overlaytrans_audio PRIVATE /W4 /utf-8)
endif()

add_library(overlaytrans_subtitle STATIC src/overlaytrans/subtitle/Srt.cpp)
target_include_directories(overlaytrans_subtitle PUBLIC src)
target_compile_features(overlaytrans_subtitle PUBLIC cxx_std_20)
option(OVERLAYTRANS_ENABLE_SERVER "Build the Windows loopback subtitle server" ${WIN32})
if(OVERLAYTRANS_ENABLE_SERVER)
    if(NOT WIN32)
        message(FATAL_ERROR "The subtitle server currently requires Windows")
    endif()
    add_subdirectory(src/overlaytrans/network)
endif()

add_executable(overlaytrans src/overlaytrans/command/main.cpp)
# Track menu changes even when localized MSVC /showIncludes output is unavailable.
set_property(SOURCE src/overlaytrans/command/main.cpp APPEND PROPERTY OBJECT_DEPENDS
    "${PROJECT_SOURCE_DIR}/src/overlaytrans/command/LiveMenu.h")
target_link_libraries(overlaytrans PRIVATE overlaytrans_audio overlaytrans_subtitle)
if(OVERLAYTRANS_ENABLE_SERVER)
    target_link_libraries(overlaytrans PRIVATE overlaytrans_network)
    target_compile_definitions(overlaytrans PRIVATE OVERLAYTRANS_ENABLE_SERVER)
endif()
if(OVERLAYTRANS_ENABLE_SPEECH AND OVERLAYTRANS_ENABLE_API_TRANSLATION)
    target_sources(overlaytrans PRIVATE src/overlaytrans/command/SubtitleCommand.cpp)
    target_compile_definitions(overlaytrans PRIVATE OVERLAYTRANS_ENABLE_SUBTITLE_PIPELINE)
endif()
if(OVERLAYTRANS_ENABLE_API_TRANSLATION)
    target_link_libraries(overlaytrans PRIVATE overlaytrans_api_translation)
    target_compile_definitions(overlaytrans PRIVATE OVERLAYTRANS_ENABLE_API_TRANSLATION)
endif()
if(OVERLAYTRANS_ENABLE_SPEECH)
    target_link_libraries(overlaytrans PRIVATE overlaytrans_speech)
    target_compile_definitions(overlaytrans PRIVATE OVERLAYTRANS_ENABLE_SPEECH)
endif()
if(MSVC)
    target_compile_options(overlaytrans PRIVATE /W4 /utf-8)
endif()

include(CTest)
if(BUILD_TESTING)
    if(OVERLAYTRANS_ENABLE_API_TRANSLATION)
        add_executable(translation_compare tests/translation/Compare.cpp)
        target_link_libraries(translation_compare PRIVATE overlaytrans_api_translation)
        target_include_directories(translation_compare SYSTEM PRIVATE
            $<TARGET_PROPERTY:overlaytrans_api_translation,INCLUDE_DIRECTORIES>)
        add_test(NAME translation.comparison_dry_run COMMAND translation_compare
            "${PROJECT_SOURCE_DIR}/tests/translation/Comparison.jsonl")
        add_executable(api_translation_tests tests/translation/ApiTranslationTests.cpp)
        target_link_libraries(api_translation_tests PRIVATE overlaytrans_api_translation)
        if(MSVC)
            target_compile_options(api_translation_tests PRIVATE /utf-8)
        endif()
        add_test(NAME translation.api_providers COMMAND api_translation_tests)
    endif()
    if(OVERLAYTRANS_ENABLE_SERVER)
        add_executable(live_pipeline_tests tests/network/LivePipelineTests.cpp)
        target_link_libraries(live_pipeline_tests PRIVATE overlaytrans_network)
        add_test(NAME network.live_pipeline COMMAND live_pipeline_tests)
        set_tests_properties(network.live_pipeline PROPERTIES TIMEOUT 25)
        if(OVERLAYTRANS_ENABLE_SPEECH)
            add_executable(live_replay tests/network/LiveReplay.cpp)
            target_link_libraries(live_replay PRIVATE overlaytrans_network overlaytrans_speech overlaytrans_audio)
        endif()
        add_executable(subtitle_server_helper tests/network/SubtitleServerHelper.cpp)
        target_link_libraries(subtitle_server_helper PRIVATE overlaytrans_network)
    endif()
    find_program(OVERLAYTRANS_NODE_EXECUTABLE node)
    if(OVERLAYTRANS_NODE_EXECUTABLE)
        if(WIN32)
            add_test(NAME translation.chatgpt COMMAND "${OVERLAYTRANS_NODE_EXECUTABLE}" --test
                "${PROJECT_SOURCE_DIR}/tests/translation/ChatGPTTests.mjs")
        endif()
        set(OVERLAYTRANS_TAB_WAV "" CACHE FILEPATH "Japanese WAV for a real Chromium capture test")
        set(OVERLAYTRANS_TAB_WHISPER "" CACHE FILEPATH "Multilingual Whisper model for Chromium")
        if(OVERLAYTRANS_ENABLE_SERVER AND OVERLAYTRANS_ENABLE_SPEECH AND OVERLAYTRANS_ENABLE_API_TRANSLATION
           AND OVERLAYTRANS_TAB_WAV AND OVERLAYTRANS_TAB_WHISPER)
            add_test(NAME config.live_profile COMMAND "${OVERLAYTRANS_NODE_EXECUTABLE}" --test
                "${PROJECT_SOURCE_DIR}/tests/config/LiveProfileTests.mjs")
            add_test(NAME browser.provider_menu COMMAND "${OVERLAYTRANS_NODE_EXECUTABLE}"
                "${PROJECT_SOURCE_DIR}/tests/command/extension/ProviderMenu.cjs"
                "$<TARGET_FILE:overlaytrans>" "${OVERLAYTRANS_TAB_WHISPER}" "${PROJECT_BINARY_DIR}/extension")
            set_tests_properties(browser.provider_menu PROPERTIES TIMEOUT 60 LABELS integration)
            add_test(NAME browser.review_menu COMMAND "${OVERLAYTRANS_NODE_EXECUTABLE}"
                "${PROJECT_SOURCE_DIR}/tests/command/extension/ReviewMenu.cjs"
                "$<TARGET_FILE:overlaytrans>" "${OVERLAYTRANS_TAB_WHISPER}" "${PROJECT_BINARY_DIR}/extension")
            set_tests_properties(browser.review_menu PROPERTIES TIMEOUT 60 LABELS integration)
            add_test(NAME browser.real_tab_capture COMMAND "${OVERLAYTRANS_NODE_EXECUTABLE}"
                "${PROJECT_SOURCE_DIR}/tests/command/extension/TabCapture.cjs"
                "$<TARGET_FILE_DIR:overlaytrans>" "${OVERLAYTRANS_TAB_WHISPER}"
                "${OVERLAYTRANS_TAB_WAV}" "${PROJECT_BINARY_DIR}/extension")
            set_tests_properties(browser.real_tab_capture PROPERTIES TIMEOUT 90 LABELS integration)
            add_test(NAME browser.chat_capture COMMAND "${OVERLAYTRANS_NODE_EXECUTABLE}"
                "${PROJECT_SOURCE_DIR}/tests/command/extension/TabCapture.cjs"
                "$<TARGET_FILE_DIR:overlaytrans>" "${OVERLAYTRANS_TAB_WHISPER}"
                "${OVERLAYTRANS_TAB_WAV}" "${PROJECT_BINARY_DIR}/extension")
            set_tests_properties(browser.chat_capture PROPERTIES TIMEOUT 60 LABELS integration
                ENVIRONMENT "OVERLAYTRANS_TEST_CHAT=1")
            add_test(NAME browser.chat_platforms COMMAND "${OVERLAYTRANS_NODE_EXECUTABLE}"
                "${PROJECT_SOURCE_DIR}/tests/chat/BrowserSmoke.cjs"
                "$<TARGET_FILE_DIR:overlaytrans>" "${PROJECT_BINARY_DIR}/extension")
            set_tests_properties(browser.chat_platforms PROPERTIES TIMEOUT 60 LABELS integration)
        endif()
        set(browser_test_environment "OVERLAYTRANS_EXTENSION_DIR=${PROJECT_BINARY_DIR}/extension")
        if(TARGET subtitle_server_helper)
            list(APPEND browser_test_environment "OVERLAYTRANS_SERVER_HELPER=$<TARGET_FILE:subtitle_server_helper>")
        endif()
        add_test(NAME browser.extension COMMAND ${CMAKE_COMMAND} -E env
            ${browser_test_environment}
            "${OVERLAYTRANS_NODE_EXECUTABLE}" --test
            "${PROJECT_SOURCE_DIR}/tests/network/extension/SubtitleClientTests.mjs"
            "${PROJECT_SOURCE_DIR}/tests/subtitle/extension/OverlayTests.cjs"
            "${PROJECT_SOURCE_DIR}/tests/command/extension/BackgroundTests.mjs"
            "${PROJECT_SOURCE_DIR}/tests/command/extension/StoreTests.mjs")
    endif()
    if(OVERLAYTRANS_ENABLE_SERVER)
        find_package(Python3 COMPONENTS Interpreter QUIET)
        if(Python3_FOUND)
            if(TARGET api_translation_tests)
                add_test(NAME translation.transport COMMAND "${Python3_EXECUTABLE}"
                    "${PROJECT_SOURCE_DIR}/tests/translation/TransportTests.py" $<TARGET_FILE:api_translation_tests>)
            endif()
            add_test(NAME network.subtitle_server COMMAND "${Python3_EXECUTABLE}"
                "${PROJECT_SOURCE_DIR}/tests/network/SubtitleServerTests.py" $<TARGET_FILE:subtitle_server_helper>)
            add_test(NAME network.live_subtitle_server COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/network/SubtitleServerTests.py" $<TARGET_FILE:subtitle_server_helper> live)
            set_tests_properties(network.subtitle_server network.live_subtitle_server PROPERTIES TIMEOUT 30)
        endif()
    endif()
    add_executable(wav_input_tests tests/audio/WavInputTests.cpp)
    target_link_libraries(wav_input_tests PRIVATE overlaytrans_audio)
    add_test(NAME audio.wav_input COMMAND wav_input_tests)
    add_executable(speech_buffer_tests tests/audio/SpeechBufferTests.cpp)
    target_link_libraries(speech_buffer_tests PRIVATE overlaytrans_audio)
    add_test(NAME audio.speech_buffer COMMAND speech_buffer_tests)
    add_executable(srt_tests tests/subtitle/SrtTests.cpp)
    target_link_libraries(srt_tests PRIVATE overlaytrans_subtitle)
    add_test(NAME subtitle.srt COMMAND srt_tests)
    if(OVERLAYTRANS_ENABLE_SPEECH)
        add_executable(speech_benchmark tests/speech/SpeechBenchmark.cpp)
        target_link_libraries(speech_benchmark PRIVATE overlaytrans_speech overlaytrans_audio)
        add_executable(segment_replay tests/speech/SegmentReplay.cpp)
        target_link_libraries(segment_replay PRIVATE overlaytrans_speech overlaytrans_audio)
        if(WIN32)
            target_link_libraries(speech_benchmark PRIVATE dxgi psapi)
        endif()
        add_executable(align_tests tests/speech/AlignAttTests.cpp)
        target_link_libraries(align_tests PRIVATE overlaytrans_speech overlaytrans_audio)
        target_compile_options(align_tests PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
        add_test(NAME speech.align_policy COMMAND align_tests)
        add_executable(transcribe_tests tests/speech/TranscribeTests.cpp)
        target_link_libraries(transcribe_tests PRIVATE overlaytrans_speech)
        add_test(NAME speech.input_validation COMMAND transcribe_tests)
        set(OVERLAYTRANS_TEST_SPEECH_MODEL "" CACHE FILEPATH "Optional Whisper model for the real English recognition smoke test")
        if(OVERLAYTRANS_TEST_SPEECH_MODEL)
            FetchContent_GetProperties(whisper)
            add_test(NAME speech.recognition_smoke COMMAND overlaytrans transcribe
                "${OVERLAYTRANS_TEST_SPEECH_MODEL}" "${whisper_SOURCE_DIR}/samples/jfk.wav" en)
            set_tests_properties(speech.recognition_smoke PROPERTIES
                PASS_REGULAR_EXPRESSION "fellow Americans" TIMEOUT 120 LABELS integration)
        endif()
    endif()
endif()

# Stage just the native application, assembled MV3 extension and documentation.
# Upstream model weights and local user settings are intentionally excluded.
install(TARGETS overlaytrans RUNTIME DESTINATION . COMPONENT OverlayTrans)
install(DIRECTORY "${PROJECT_BINARY_DIR}/extension/" DESTINATION extension COMPONENT OverlayTrans
    FILES_MATCHING PATTERN "*.js" PATTERN "*.mjs" PATTERN "*.html" PATTERN "*.css" PATTERN "*.png" PATTERN "manifest.json")
install(FILES src/overlaytrans/config/LiveProfile.mjs DESTINATION config COMPONENT OverlayTrans)
install(DIRECTORY src/overlaytrans/translation/chatgpt DESTINATION . COMPONENT OverlayTrans)
install(FILES src/overlaytrans/command/Start-Live.ps1 src/overlaytrans/command/Start-Live.cmd LICENSE docs/live.md docs/NOTICE.txt DESTINATION . COMPONENT OverlayTrans)
