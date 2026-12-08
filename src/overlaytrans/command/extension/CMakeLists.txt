set(extension_output "${PROJECT_BINARY_DIR}/extension")
add_custom_target(overlaytrans_extension ALL
    COMMAND ${CMAKE_COMMAND} -E make_directory "${extension_output}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/manifest.json" "${extension_output}/manifest.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Background.mjs" "${extension_output}/background.mjs"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Popup.html" "${extension_output}/popup.html"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Popup.css" "${extension_output}/popup.css"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/Popup.mjs" "${extension_output}/popup.mjs"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PROJECT_SOURCE_DIR}/src/overlaytrans/network/extension/SubtitleClient.mjs" "${extension_output}/client.mjs"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PROJECT_SOURCE_DIR}/src/overlaytrans/subtitle/extension/Overlay.js" "${extension_output}/overlay.js"
    VERBATIM
)
