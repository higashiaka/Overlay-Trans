#pragma once

#include <filesystem>
#include <string>

namespace overlaytrans::translation {
// One CPU batch request using an instruction GGUF model with a supported chat template.
// Text and result are UTF-8. Failures, including output truncation, throw runtime_error.
std::string translate(const std::filesystem::path& model, const std::string& text,
                      const std::string& targetLanguage);
}
