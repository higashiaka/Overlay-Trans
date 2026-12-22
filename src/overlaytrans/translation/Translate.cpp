#include "Translate.h"

#include <llama.h>

#include <memory>
#include <stdexcept>
#include <vector>

namespace overlaytrans::translation {
std::string translate(const std::filesystem::path& path, const std::string& text,
                      const std::string& targetLanguage) {
    if (text.empty() || text.size() > 4096 || text.find('\0') != std::string::npos ||
        text.find_first_not_of(" \t\r\n") == std::string::npos)
        throw std::runtime_error("Expected 1 to 4096 bytes of translation text without NUL");
    if (targetLanguage.empty() || targetLanguage.size() > 64 ||
        targetLanguage.find_first_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz") == std::string::npos ||
        targetLanguage.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz -") != std::string::npos)
        throw std::runtime_error("Expected a target language name in ASCII letters");

    // This initial batch command makes one request at a time.
    struct Backend {
        Backend() { llama_backend_init(); }
        ~Backend() { llama_backend_free(); }
    } backend;
    auto modelOptions = llama_model_default_params();
    modelOptions.n_gpu_layers = 0;
    const auto utf8Path = path.u8string();
    std::unique_ptr<llama_model, decltype(&llama_model_free)> model(
        llama_model_load_from_file(reinterpret_cast<const char*>(utf8Path.c_str()), modelOptions),
        llama_model_free);
    if (!model) throw std::runtime_error("Cannot load translation model");
    const char* chatTemplate = llama_model_chat_template(model.get(), nullptr);
    if (!chatTemplate) throw std::runtime_error("Translation model requires a chat template");
    const std::string instruction = "Translate the following text into " + targetLanguage +
        ". Output only the translation, without explanations.\n\n" + text;
    const llama_chat_message message{"user", instruction.c_str()};
    std::vector<char> prompt(instruction.size() + 1024);
    int promptSize = llama_chat_apply_template(chatTemplate, &message, 1, true,
                                              prompt.data(), static_cast<int>(prompt.size()));
    if (promptSize > static_cast<int>(prompt.size())) {
        prompt.resize(promptSize);
        promptSize = llama_chat_apply_template(chatTemplate, &message, 1, true,
                                               prompt.data(), static_cast<int>(prompt.size()));
    }
    if (promptSize <= 0 || promptSize > static_cast<int>(prompt.size()))
        throw std::runtime_error("Unsupported translation chat template");
    const auto* vocabulary = llama_model_get_vocab(model.get());
    std::vector<llama_token> tokens(2048);
    const int count = llama_tokenize(vocabulary, prompt.data(), promptSize, tokens.data(),
                                    static_cast<int>(tokens.size()), true, true);
    constexpr int outputLimit = 256;
    if (count <= 0 || count > 2048 - outputLimit)
        throw std::runtime_error("Translation input exceeds model context limit");
    tokens.resize(count);
    auto contextOptions = llama_context_default_params();
    contextOptions.n_ctx = 2048;
    contextOptions.n_batch = 2048;
    contextOptions.n_threads = 4;
    contextOptions.n_threads_batch = 4;
    std::unique_ptr<llama_context, decltype(&llama_free)> context(
        llama_init_from_model(model.get(), contextOptions), llama_free);
    if (!context) throw std::runtime_error("Cannot create translation context");
    std::unique_ptr<llama_sampler, decltype(&llama_sampler_free)> sampler(
        llama_sampler_init_greedy(), llama_sampler_free);
    if (!sampler) throw std::runtime_error("Cannot create translation sampler");
    if (llama_decode(context.get(), llama_batch_get_one(tokens.data(), count)) != 0)
        throw std::runtime_error("Cannot evaluate translation input");
    std::string result;
    for (int i = 0; i < outputLimit; ++i) {
        auto token = llama_sampler_sample(sampler.get(), context.get(), -1);
        if (llama_vocab_is_eog(vocabulary, token)) {
            const auto first = result.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) throw std::runtime_error("Translation model returned empty text");
            return result.substr(first, result.find_last_not_of(" \t\r\n") - first + 1);
        }
        std::vector<char> piece(256);
        int length = llama_token_to_piece(vocabulary, token, piece.data(), static_cast<int>(piece.size()), 0, false);
        if (length < 0) {
            piece.resize(-length);
            length = llama_token_to_piece(vocabulary, token, piece.data(), static_cast<int>(piece.size()), 0, false);
        }
        if (length < 0) throw std::runtime_error("Cannot decode translation token");
        result.append(piece.data(), length);
        if (llama_decode(context.get(), llama_batch_get_one(&token, 1)) != 0)
            throw std::runtime_error("Translation generation failed");
    }
    throw std::runtime_error("Translation exceeded output token limit");
}
}
