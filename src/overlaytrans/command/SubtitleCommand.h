#pragma once

#include "overlaytrans/subtitle/Subtitle.h"
#include "overlaytrans/translation/Translate.h"
#include <filesystem>
#include <optional>

namespace overlaytrans::command {
subtitle::Subtitle createSubtitleFromWav(const std::filesystem::path& speechModel,
    const translation::Translator& translateText, const std::filesystem::path& wav,
    const std::string& sourceLanguage, std::optional<int> gpuDevice);
}
