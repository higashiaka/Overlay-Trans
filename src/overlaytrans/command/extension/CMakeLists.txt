set(extension_output "${PROJECT_BINARY_DIR}/extension")
add_custom_target(overlaytrans_extension ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "${extension_output}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/manifest.json" "${extension_output}/manifest.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Background.mjs" "${extension_output}/background.mjs"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Popup.html" "${extension_output}/popup.html"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Popup.css" "${extension_output}/popup.css"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Popup.mjs" "${extension_output}/popup.mjs"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PROJECT_SOURCE_DIR}/src/overlaytrans/network/extension/SubtitleClient.mjs" "${extension_output}/client.mjs"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PROJECT_SOURCE_DIR}/src/overlaytrans/subtitle/extension/Reading.js" "${extension_output}/reading.js"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PROJECT_SOURCE_DIR}/src/overlaytrans/subtitle/extension/Overlay.js" "${extension_output}/overlay.js"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Offscreen.html" "${extension_output}/offscreen.html"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Offscreen.mjs" "${extension_output}/offscreen.mjs"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PROJECT_SOURCE_DIR}/src/overlaytrans/audio/extension/PlayerAudio.js" "${extension_output}/player-audio.js"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PROJECT_SOURCE_DIR}/src/overlaytrans/audio/extension/PcmCapture.js" "${extension_output}/pcm-capture.js"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PROJECT_SOURCE_DIR}/src/overlaytrans/chat/extension/Chat.js" "${extension_output}/chat.js"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Pairing.mjs" "${extension_output}/pairing.mjs"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Viewer.html" "${extension_output}/viewer.html"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Viewer.mjs" "${extension_output}/viewer.mjs"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Viewer.css" "${extension_output}/viewer.css"
    VERBATIM
)
