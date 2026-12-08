#pragma once

#include "overlaytrans/subtitle/Subtitle.h"
#include <filesystem>

namespace overlaytrans::command {
subtitle::Subtitle createSubtitleFromWav(const std::filesystem::path& speechModel,
    const std::filesystem::path& translationModel, const std::filesystem::path& wav,
    const std::string& sourceLanguage, const std::string& targetLanguage);
}
