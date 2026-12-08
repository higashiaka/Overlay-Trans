#include "audio/ring_buffer.h"
#include "audio/browser_audio.h"
#include "audio/vad_segmenter.h"
#include "audio/wav_writer.h"
#include "capture/audio_file_reader.h"
#include "capture/loopback_capture.h"
#include "inference/deepl_translator.h"
#include "inference/omniroute_translator.h"
#include "inference/drafted_translator.h"
#include "inference/hardware_profile.h"
#include "inference/recognition_worker.h"
#include "inference/translation_worker.h"
#include "inference/voice_matcher.h"
#include "inference/speech_recognizer.h"
#include "inference/translator.h"
#include "inference/cli_translator.h"
#include "net/winhttp_client.h"
#include "server/pairing_token.h"
#include "server/subtitle_server.h"
#include "text/script.h"
#include "tray/tray_icon.h"
#include "translation_settings.h"

#define NOMINMAX
#include <windows.h>

#include <shlobj.h>

#include <cctype>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace overlay_trans;
using Clock = std::chrono::steady_clock;

constexpr const char* DEFAULT_VAD_MODEL = "ggml-silero-v6.2.0.bin";
constexpr const char* DEFAULT_STT_MODEL = "ggml-large-v3-turbo-q5_0.bin";
constexpr const char* DEFAULT_LLM_MODEL = "gemma-3-4b-it-Q4_K_M.gguf";
constexpr const char* DEFAULT_VOICE_MODEL = "3dspeaker_speech_campplus_sv_zh_en_16k-common_advanced.onnx";

struct Options {
    // 지정하지 않으면 모델 폴더(default_models_folder)의 기본 모델을 쓴다.
    std::filesystem::path vad_model;
    std::filesystem::path stt_model;
    std::filesystem::path llm_model;
    std::filesystem::path voice_model;
    std::filesystem::path input_file;  // 비어 있으면 시스템 오디오를 캡처한다.
    std::filesystem::path dump_wav;    // 비어 있으면 덤프하지 않는다.
    std::filesystem::path glossary;    // 번역 용어집 파일. 비어 있으면 사용하지 않는다.
    std::string language = "auto";
    std::string stt_hint;  // STT에 미리 알려 줄 이름과 용어
    // local, deepl, remote, remote-hybrid; legacy modes remain supported.
    std::string translator = "local";
    std::string target_language = "Korean";
    std::string deepl_key;
    std::string codex_model;
    std::string claude_model;
    std::string llm_service = "codex";
    std::string omniroute_url = "http://localhost:20128/v1";
    std::string omniroute_model;
    std::string omniroute_key;
    bool chat_context = false;  // 확장 프로그램이 보낸 채팅을 번역 맥락으로 쓸지
    bool early_stt = true;  // 발화가 끝났다고 확정되기 전에 인식을 미리 시작할지
    bool merge_sentences = true;  // 끊어서 내보낸 말이 이어지면 합쳐서 다시 번역할지
    bool stt_context = true;  // 방송 이름과 직전에 인식한 말을 음성 인식에 맥락으로 알려 줄지
    // 목소리가 다른 사람의 말은 앞 문장에 합치지 않을지. 혼자 하는 방송에서도 맞장구 뒤의 말이나 BGM이 바뀐 구간을
    // 다른 사람으로 잘못 보고 합치기를 대부분 막아서(비교 8번 중 7번) 기본으로 끈다. 여러 사람이 하는 방송에서 켠다.
    bool voice_match = false;
    bool background = false;  // 시작한 뒤 콘솔 창을 숨기고 알림 영역 아이콘으로만 둘지
    bool stream_subtitles = true;  // 번역문이 다 만들어지기 전에 만들어진 부분부터 자막으로 보낼지
    bool use_gpu = true;  // GPU 프리셋(Vulkan, OpenCL)으로 빌드한 경우에만 효과가 있다.
    int gpu_device = 0;
    int port = 47815;  // 확장 프로그램과 통신하는 로컬 포트
    int llm_gpu_layers = -1;  // 번역 모델에서 GPU에 올릴 층 수. -1이면 전부.
    // STT가 한 번에 계산하는 길이(한 칸에 20ms). 발화는 길어야 6초 남짓이므로 모델 기본값(1500칸=30초)의
    // 절반으로 줄여 인식 시간을 1/3로 줄인다. 0이면 모델 기본값을 쓴다.
    int stt_audio_context = 768;
    // 쉼 없는 발화를 STT로 넘기는 최대 대기 길이. 짧게 하면 지연과 문맥 길이를 맞바꾼다.
    uint32_t stt_max_buffer_ms = 6000;
    bool valid_stt_buffer = true;
    bool alignatt = false;
    bool alignatt_word_boundaries = false;
};

// 콘솔 출력 코드 페이지(UTF-8)에 맞춰 경로를 문자열로 바꾼다.
std::string to_utf8(const std::filesystem::path& path) {
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

// 기본 모델을 찾을 폴더. 설치된 앱은 실행 파일 옆의 models 폴더에 모델을 둔다.
// 그 폴더가 없으면 저장소 루트에서 실행한 것으로 보고 core/models를 쓴다.
std::filesystem::path default_models_folder() {
    wchar_t exe_path[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    if (length > 0 && length < MAX_PATH) {
        const std::filesystem::path installed = std::filesystem::path(exe_path).parent_path() / "models";
        std::error_code error;
        if (std::filesystem::is_directory(installed, error)) {
            return installed;
        }
    }
    return "core/models";
}

Options parse_options(int argc, wchar_t** argv) {
    Options options;
    if (argc > 1 && std::wstring_view(argv[argc - 1]) == L"--stt-max-buffer-ms") {
        options.valid_stt_buffer = false;
    }
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::wstring_view name = argv[i];
        const std::wstring_view value = argv[i + 1];
        if (name == L"--vad-model") {
            options.vad_model = value;
        } else if (name == L"--stt-model") {
            options.stt_model = value;
        } else if (name == L"--llm-model") {
            options.llm_model = value;
        } else if (name == L"--input") {
            options.input_file = value;
        } else if (name == L"--dump-wav") {
            options.dump_wav = value;
        } else if (name == L"--glossary") {
            options.glossary = value;
        } else if (name == L"--language") {
            options.language = to_utf8(value);
        } else if (name == L"--chat-context") {
            options.chat_context = value == L"on";
        } else if (name == L"--voice-match") {
            options.voice_match = value == L"on";
        } else if (name == L"--voice-model") {
            options.voice_model = value;
        } else if (name == L"--background") {
            options.background = value == L"on";
        } else if (name == L"--stream-subtitles") {
            options.stream_subtitles = value != L"off";
        } else if (name == L"--merge-sentences") {
            options.merge_sentences = value != L"off";
        } else if (name == L"--stt-context") {
            options.stt_context = value != L"off";
        } else if (name == L"--early-stt") {
            options.early_stt = value != L"off";
        } else if (name == L"--translator") {
            options.translator = to_utf8(value);
        } else if (name == L"--llm-service") {
            options.llm_service = to_utf8(value);
        } else if (name == L"--omniroute-url") {
            options.omniroute_url = to_utf8(value);
        } else if (name == L"--omniroute-model") {
            options.omniroute_model = to_utf8(value);
        } else if (name == L"--codex-model") {
            options.codex_model = to_utf8(value);
        } else if (name == L"--claude-model") {
            options.claude_model = to_utf8(value);
        } else if (name == L"--stt-hint") {
            options.stt_hint = to_utf8(value);
        } else if (name == L"--device") {
            options.use_gpu = value != L"cpu";
        } else if (name == L"--port") {
            options.port = static_cast<int>(std::wcstol(argv[i + 1], nullptr, 10));
        } else if (name == L"--gpu-device") {
            options.gpu_device = static_cast<int>(std::wcstol(argv[i + 1], nullptr, 10));
        } else if (name == L"--stt-audio-ctx") {
            options.stt_audio_context = static_cast<int>(std::wcstol(argv[i + 1], nullptr, 10));
        } else if (name == L"--stt-max-buffer-ms") {
            wchar_t* end = nullptr;
            const long milliseconds = std::wcstol(argv[i + 1], &end, 10);
            options.valid_stt_buffer = end != argv[i + 1] && *end == L'\0' &&
                                       milliseconds >= 1000 && milliseconds <= 30000;
            if (options.valid_stt_buffer) options.stt_max_buffer_ms = static_cast<uint32_t>(milliseconds);
        } else if (name == L"--stt-alignatt") {
            options.alignatt = value == L"on";
        } else if (name == L"--stt-alignatt-word-boundaries") {
            options.alignatt_word_boundaries = value == L"on";
        } else if (name == L"--llm-gpu-layers") {
            options.llm_gpu_layers = static_cast<int>(std::wcstol(argv[i + 1], nullptr, 10));
        }
    }

    const std::filesystem::path models_folder = default_models_folder();
    if (options.vad_model.empty()) {
        options.vad_model = models_folder / DEFAULT_VAD_MODEL;
    }
    if (options.stt_model.empty()) {
        options.stt_model = models_folder / DEFAULT_STT_MODEL;
    }
    if (options.llm_model.empty()) {
        options.llm_model = models_folder / DEFAULT_LLM_MODEL;
    }
    if (options.voice_model.empty()) {
        options.voice_model = models_folder / DEFAULT_VOICE_MODEL;
    }
    return options;
}

// 페어링 키를 저장하는 파일. 사용자별 로컬 앱 데이터 폴더 아래에 둔다.
std::filesystem::path pairing_token_path() {
    std::filesystem::path folder = ".";
    PWSTR local_app_data = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local_app_data))) {
        folder = local_app_data;
    }
    CoTaskMemFree(local_app_data);
    return folder / "OverlayTrans" / "pairing-token.txt";
}

// 환경 변수를 읽는다. 없으면 빈 문자열을 반환한다.
std::string read_environment_variable(const char* name) {
    const DWORD length = GetEnvironmentVariableA(name, nullptr, 0);
    if (length == 0) {
        return {};
    }
    std::string value(length, '\0');
    value.resize(GetEnvironmentVariableA(name, value.data(), length));
    return value;
}

// UTF-8 텍스트 파일 전체를 읽는다. 열 수 없으면 false를 반환한다.
bool read_text_file(const std::filesystem::path& path, std::string& text) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }
    text.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    return true;
}

std::unique_ptr<Translator> create_translator(const Options& options, TranslatorConfig config) {
    if (options.translator == "codex" || options.translator == "claude") {
        return std::make_unique<CliTranslator>(options.translator,
            options.translator == "codex" ? options.codex_model : options.claude_model, std::move(config));
    }
    const bool uses_deepl = options.translator == "deepl" || options.translator == "hybrid" ||
                            options.translator == "compare" || options.translator == "codex-hybrid" || options.translator == "remote-hybrid";
    DeepLTranslatorConfig deepl_config;
    if (uses_deepl) {
        deepl_config.api_key = options.deepl_key.empty() ? read_environment_variable("DEEPL_API_KEY") : options.deepl_key;
        if (deepl_config.api_key.empty()) {
            std::fprintf(stderr, "DeepL API key is missing.\n");
            return {};
        }
        if (options.language != "auto") {
            for (const char ch : options.language) {
                deepl_config.source_language += static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
            }
        }
    }
    if (options.translator == "deepl") {
        return std::make_unique<DeepLTranslator>(std::make_unique<WinHttpClient>(), config, deepl_config);
    }
    if (options.translator == "remote" || options.translator == "remote-hybrid") {
        config.reference_drafts = options.translator == "remote-hybrid";
        std::unique_ptr<Translator> remote;
        if (options.llm_service == "omniroute") {
            HttpsRequest endpoint;
            if (options.omniroute_model.empty() || !parse_omniroute_url(options.omniroute_url, endpoint)) return {};
            remote = std::make_unique<OmniRouteTranslator>(std::make_unique<WinHttpClient>(), config,
                options.omniroute_url, options.omniroute_key, options.omniroute_model);
        } else if (options.llm_service == "codex" || options.llm_service == "claude") {
            remote = std::make_unique<CliTranslator>(options.llm_service,
                options.llm_service == "codex" ? options.codex_model : options.claude_model, config);
        } else {
            return {};
        }
        if (options.translator == "remote") return remote;
        return std::make_unique<DraftedTranslator>(
            std::make_unique<DeepLTranslator>(std::make_unique<WinHttpClient>(), config, deepl_config),
            std::move(remote), config.target_language, true);
    }
    if (options.translator == "codex-hybrid") {
        config.reference_drafts = true;
        return std::make_unique<DraftedTranslator>(
            std::make_unique<DeepLTranslator>(std::make_unique<WinHttpClient>(), config, deepl_config),
            std::make_unique<CliTranslator>("codex", options.codex_model, config), config.target_language, true);
    }
    if (options.translator == "hybrid" || options.translator == "compare") {
        config.reference_drafts = true;
    }
    auto llama_translator = std::make_unique<LlamaTranslator>();
    if (!llama_translator->init(options.llm_model, config)) {
        std::fprintf(stderr, "Failed to load translation model: %s\n", to_utf8(options.llm_model).c_str());
        return {};
    }
    if (options.translator == "hybrid" || options.translator == "compare") {
        auto drafted = std::make_unique<DraftedTranslator>(
            std::make_unique<DeepLTranslator>(std::make_unique<WinHttpClient>(), config, deepl_config),
            std::move(llama_translator), config.target_language);
        drafted->set_compare_mode(options.translator == "compare");
        return drafted;
    }
    return llama_translator;
}

// 번역 지시문에 넣을 방송 설명을 만든다.
std::string build_stream_info(const StreamContext& context) {
    std::string info;
    if (!context.channel.empty()) {
        info += "Channel: " + context.channel + ". ";
    }
    if (!context.category.empty()) {
        info += "Game or category: " + context.category + ". ";
    }
    if (!context.title.empty()) {
        info += "Title: " + context.title + ".";
    }
    return info;
}

// UTF-8 글자 수로 센 앞부분 / 뒷부분. 글자 중간에서 자르지 않는다.
std::string first_characters(std::string_view text, size_t count) {
    size_t end = 0;
    for (size_t characters = 0; end < text.size() && characters < count; ++characters) {
        do {
            ++end;
        } while (end < text.size() && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80);
    }
    return std::string(text.substr(0, end));
}

std::string last_characters(std::string_view text, size_t count) {
    size_t start = text.size();
    for (size_t characters = 0; start > 0 && characters < count; ++characters) {
        do {
            --start;
        } while (start > 0 && (static_cast<unsigned char>(text[start]) & 0xC0) == 0x80);
    }
    return std::string(text.substr(start));
}

// 확장 프로그램에서 받은 채팅 한 줄("이름: 내용")과 받은 시각.
struct ReceivedChat {
    Clock::time_point received_at;
    std::string line;
};

constexpr size_t MAX_PENDING_CHAT = 30;
// 발화 하나에 맥락으로 붙이는 채팅 수. 많이 넣을수록 번역이 느려진다.
constexpr size_t MAX_CHAT_LINES = 3;
// 채팅 한 줄에서 맥락으로 쓰는 최대 길이(바이트). 긴 채팅은 앞부분만 쓴다.
constexpr size_t MAX_CHAT_LINE_BYTES = 120;
// 이보다 오래된 채팅은 지금 하는 말과 관련이 없다고 본다.
constexpr auto MAX_CHAT_AGE = std::chrono::seconds(30);

// 긴 말은 자막이 늦지 않게 여러 구간으로 끊어서 내보낸다. 뒤 구간이 앞 구간에서 이어진 말이면,
// 앞 구간과 합친 문장을 다시 번역해 화면의 자막을 바꾼다. 이렇게 합치고 있는 문장을 담는다.
struct OpenSentence {
    std::string audio_session;
    std::string source;             // 지금까지 합친 원문
    std::vector<std::string> chat;  // 번역 맥락으로 쓴 채팅
    size_t fragment_count = 0;      // 합친 구간 수. 0이면 합치고 있는 문장이 없다.
    int64_t subtitle = 0;           // 화면에 내보낸 자막의 번호
    std::string translation;        // 화면에 내보낸 번역문
    std::vector<float> tail_voice;  // 마지막 구간의 끝부분 목소리 특징. 뽑지 못했으면 비어 있다.
};

// 앞뒤 구간의 목소리를 비교할 때 쓰는 길이(초). 앞 구간은 끝부분, 새 구간은 앞부분만 본다.
// 구간 전체를 쓰면 그 안에 여러 사람이 섞여 있을 때 목소리 특징이 흐려진다.
constexpr double VOICE_EDGE_SECONDS = 1.5;
// 맞닿은 부분의 목소리 유사도가 이보다 낮으면 다른 사람의 말로 보고 합치지 않는다.
// 여러 사람이 주고받는 클립 7개와 혼자 하는 방송 녹화본으로 정했다. 다른 사람 말을 합치는 일이 77% 줄고,
// 혼자 하는 방송에서는 합치던 것의 94%를 그대로 합친다.
constexpr float SAME_VOICE_SIMILARITY = 0.5f;

// 앞 구간과의 사이가 이보다 짧게 비었으면 이어진 말로 본다. 말하다 잠깐 쉬는 것까지 잡도록
// 발화를 끊는 기준(min_silence_ms)보다 길게 둔다. 서로 다른 짧은 문장이 합쳐지는 일도 있지만 번역에는 지장이 없다.
// 1초로 두면 같은 이야기를 잠깐 생각하며 이어 갈 때(1.0~1.5초) 따로 번역되는 일이 잦았다.
constexpr uint32_t MAX_SENTENCE_GAP_MS = 1400;
// 한 문장으로 합치는 최대 구간 수와 원문 길이(바이트). 넘으면 새 문장으로 시작한다.
// 길게 합칠수록 다시 번역하는 시간이 늘어나고, 자막 한 줄이 너무 길어져 읽기 어렵다.
// 3구간, 180바이트(일본어 약 60자)까지 합치면 쉬지 않고 말하는 방송에서 자막이 두세 문장 길이가 되었고,
// 번역 모델이 긴 문장의 뒷부분을 빠뜨리는 일도 있었다. 길이는 MAX_SENTENCE_BYTES로 막고, 구간 수는 넉넉히 둔다.
// 2구간까지만 합치면 게임 방송처럼 짧게 끊어 말할 때 한 문장이 낱말 하나씩 따로 번역되었다.
constexpr size_t MAX_SENTENCE_FRAGMENTS = 4;
constexpr size_t MAX_SENTENCE_BYTES = 105;
// 말이 끝난 뒤 번역을 시작하기까지 이보다 오래 걸렸으면 처리가 밀려 있는 것이다. 이때는 합치지 않는다.
// 같은 말을 다시 번역하는 동안 뒤의 발화가 더 늦어진다.
constexpr auto MAX_MERGE_LATENESS = std::chrono::seconds(3);

// 방송을 보는 중에 인식 하나에 쓸 수 있는 최대 시간(ms). 이보다 오래 걸린 자막은 이미 늦었고, 뒤의 발화까지 밀리게 한다.
constexpr uint32_t LIVE_STT_TIME_LIMIT_MS = 4000;

// 음성 인식에 맥락으로 알려 줄 방송 이름(채널, 카테고리, 제목)과 직전 발화의 최대 길이(글자 수), 직전 발화 수.
// whisper는 앞선 말을 일정 길이(224토큰)까지만 받으므로 짧게 둔다. 방송 제목은 길면 앞부분만 쓴다.
constexpr size_t MAX_STT_NAME_CHARACTERS = 60;
constexpr size_t MAX_STT_RECENT_CHARACTERS = 80;
constexpr size_t MAX_STT_RECENT_LINES = 3;

double to_seconds(Clock::duration duration) {
    return std::chrono::duration<double>(duration).count();
}

// 파일을 처음부터 끝까지 가능한 한 빠르게 처리한다.
int run_file(const Options& options, const CaptureConfig& config, VadSegmenter& vad, RecognitionWorker& worker) {
    AudioFileReader reader;
    if (!reader.open(options.input_file, config.sample_rate, config.channels)) {
        std::fprintf(stderr, "Failed to open audio file: %s (%s)\n", to_utf8(options.input_file).c_str(),
                     reader.last_error().c_str());
        return 1;
    }

    const size_t chunk_frames = config.sample_rate / 10;
    std::vector<float> chunk(chunk_frames * config.channels);
    uint64_t total_frames = 0;
    const auto started_at = Clock::now();

    while (true) {
        const size_t frame_count = reader.read(chunk.data(), chunk_frames);
        if (frame_count == 0) {
            break;
        }
        total_frames += frame_count;
        vad.process(chunk.data(), frame_count * config.channels);
    }
    vad.flush();
    worker.wait_until_idle();

    std::printf("Processed %.1f s of audio in %.1f s.\n",
                static_cast<double>(total_frames) / static_cast<double>(config.sample_rate),
                to_seconds(Clock::now() - started_at));
    return 0;
}

// 앱을 끝내라는 신호. 콘솔에서 Enter나 Ctrl+C를 누르거나, 알림 영역 메뉴에서 종료를 고르면 켜진다.
HANDLE quit_event() {
    static const HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    return event;
}

BOOL WINAPI on_console_event(DWORD event) {
    SetEvent(quit_event());
    // 콘솔 창을 닫으면 이 함수가 끝나는 대로 프로세스가 강제로 끝난다. 정리(알림 영역 아이콘 제거)할 시간을 준다.
    if (event == CTRL_CLOSE_EVENT || event == CTRL_LOGOFF_EVENT || event == CTRL_SHUTDOWN_EVENT) {
        Sleep(3000);
    }
    return TRUE;
}

// 시스템 오디오를 캡처해 종료 신호(quit_event)가 올 때까지 처리한다.
int run_live(const Options& options, const CaptureConfig& config, const VadConfig& vad_config, VadSegmenter& vad,
             RecognitionWorker& worker, const std::string& pairing_code, BrowserAudioInput& browser_audio,
             std::string& processing_session, int64_t& processing_ended_at_ms) {
    const size_t samples_per_second = static_cast<size_t>(config.sample_rate) * config.channels;

    WavWriter wav_dump;
    if (!options.dump_wav.empty() &&
        !wav_dump.open(options.dump_wav, config.sample_rate, static_cast<uint16_t>(config.channels))) {
        std::fprintf(stderr, "Failed to open WAV file: %s\n", to_utf8(options.dump_wav).c_str());
        return 1;
    }

    // 소비 스레드가 잠시 멈춰도 버틸 수 있도록 10초 분량을 확보한다.
    RingBuffer ring(samples_per_second * 10);

    LoopbackCapture capture;
    const bool started = capture.start(config, [&](const float* frames, uint32_t frame_count) {
        if (!browser_audio.active()) ring.write(frames, static_cast<size_t>(frame_count) * config.channels);
    });
    if (!started) {
        std::fprintf(stderr, "Failed to start loopback capture: %s\n", capture.last_error().c_str());
        return 1;
    }

    browser_audio.set_ready(true);
    std::jthread consumer([&](std::stop_token stop) {
        constexpr auto IDLE_SLEEP = std::chrono::milliseconds(10);
        std::vector<float> chunk(samples_per_second / 10);
        auto idle_time = std::chrono::milliseconds(0);

        while (true) {
            const auto session = browser_audio.session();
            if (session != processing_session) {
                vad.reset();
                processing_session = session;
                processing_ended_at_ms = 0;
                // Drain system samples captured before the switch. Only this thread reads the ring.
                while (ring.read(chunk.data(), chunk.size()) != 0) {}
            }
            if (!session.empty()) {
                if (stop.stop_requested()) break;
                BrowserAudioInput::Chunk input;
                if (browser_audio.pop(input)) {
                    if (input.session != processing_session) continue;
                    if (wav_dump.is_open()) wav_dump.write(input.samples.data(), input.samples.size());
                    // Feed at most one VAD window so the source clock is accurate within 32 ms.
                    for (size_t offset = 0; offset < input.samples.size();) {
                        const size_t count = std::min(size_t{512}, input.samples.size() - offset);
                        processing_ended_at_ms = input.ended_at_ms -
                            static_cast<int64_t>((input.samples.size() - offset - count) * 1000 / 16000);
                        vad.process(input.samples.data() + offset, count);
                        offset += count;
                    }
                } else {
                    std::this_thread::sleep_for(IDLE_SLEEP);
                }
                continue;
            }
            const size_t read_count = ring.read(chunk.data(), chunk.size());
            if (read_count == 0) {
                // 종료 요청을 받아도 버퍼에 남은 샘플은 모두 처리한 뒤 끝낸다.
                if (stop.stop_requested()) {
                    break;
                }

                // 재생 중인 소리가 없으면 루프백 입력이 끊기므로, 진행 중인 발화를 여기서 마무리한다.
                std::this_thread::sleep_for(IDLE_SLEEP);
                idle_time += IDLE_SLEEP;
                if (idle_time >= std::chrono::milliseconds(vad_config.min_silence_ms)) {
                    vad.flush();
                    idle_time = std::chrono::milliseconds(0);
                }
                continue;
            }

            idle_time = std::chrono::milliseconds(0);
            if (wav_dump.is_open()) {
                wav_dump.write(chunk.data(), read_count);
            }
            vad.process(chunk.data(), read_count);
        }

        vad.flush();
    });

    TrayIcon tray;
    const bool tray_ready = tray.start({
        .tooltip = L"OverLay-Trans " OVERLAY_TRANS_VERSION_W,
        .pairing_code = std::wstring(pairing_code.begin(), pairing_code.end()),
        .on_quit = [] { SetEvent(quit_event()); },
    });
    if (!tray_ready) {
        std::fprintf(stderr, "Failed to create the tray icon. Press Enter in this window to stop.\n");
    } else if (options.background) {
        set_console_visible(false);
        tray.notify(L"OverLay-Trans 실행 중",
                    L"알림 영역의 아이콘을 오른쪽 클릭하면 페어링 코드 복사, 로그 보기, 종료를 할 수 있습니다.");
    }

    std::printf("Capturing system audio (%u Hz, %u ch). Press Enter to stop.\n", config.sample_rate,
                config.channels);
    SetConsoleCtrlHandler(on_console_event, TRUE);
    // Enter를 기다리는 스레드는 끝낼 방법이 없으므로 떼어 놓는다. 프로세스가 끝나면 함께 끝난다.
    std::thread([] {
        if (std::getchar() != EOF) {
            SetEvent(quit_event());
        }
    }).detach();
    WaitForSingleObject(quit_event(), INFINITE);

    capture.stop();
    browser_audio.set_ready(false);
    worker.stop();
    consumer.request_stop();
    consumer.join();
    wav_dump.close();

    std::printf("Dropped %llu samples.\n", static_cast<unsigned long long>(ring.dropped_samples()));
    return 0;
}

}  // namespace

// 한글/일본어가 들어간 파일 경로를 받을 수 있도록 유니코드 인자를 사용한다.
int wmain(int argc, wchar_t** argv) {
    if (argc == 2 && std::wcscmp(argv[1], L"--probe-hardware") == 0) {
        const HardwareProfile profile = probe_hardware();
        std::printf("{\"vulkan\":%s,\"free_vram_mb\":%zu,\"total_vram_mb\":%zu}\n",
                    profile.gpu ? "true" : "false", profile.free_vram_mb, profile.total_vram_mb);
        return 0;
    }
    // 인식 결과(UTF-8)가 콘솔에서 깨지지 않게 한다.
    SetConsoleOutputCP(CP_UTF8);
    std::printf("OverLay-Trans %s\n", OVERLAY_TRANS_VERSION);

    Options options = parse_options(argc, argv);
    if (!options.valid_stt_buffer) {
        std::fprintf(stderr, "--stt-max-buffer-ms must be an integer between 1000 and 30000.\n");
        return 1;
    }
    if (options.alignatt && options.stt_max_buffer_ms > 15000) {
        std::fprintf(stderr, "AlignAtt requires --stt-max-buffer-ms <= 15000 to keep one decoder window.\n");
        return 1;
    }
    const TranslationSettings saved_settings = load_translation_settings();
    if (std::filesystem::exists(translation_settings_path())) {
        options.language = saved_settings.source_language;
        options.target_language = saved_settings.target_language;
        options.translator = saved_settings.translator;
        options.deepl_key = saved_settings.deepl_key;
        options.codex_model = saved_settings.codex_model;
        options.claude_model = saved_settings.claude_model;
        options.llm_service = saved_settings.llm_service;
        options.omniroute_url = saved_settings.omniroute_url;
        options.omniroute_model = saved_settings.omniroute_model;
        options.omniroute_key = saved_settings.omniroute_key;
    }
    if (options.omniroute_key.empty()) options.omniroute_key = read_environment_variable("OMNIROUTE_API_KEY");
    const CaptureConfig config;
    VadConfig vad_config;
    vad_config.max_speech_ms = options.stt_max_buffer_ms;
    // 짧은 버퍼에서도 앞부분 대부분을 잘라내지 않도록 뒤쪽 절반 안에서 경계를 찾는다.
    if (vad_config.forced_cut_lookback_ms > vad_config.max_speech_ms / 2) {
        vad_config.forced_cut_lookback_ms = vad_config.max_speech_ms / 2;
    }
    if (!options.early_stt || options.alignatt) {
        vad_config.early_silence_ms = 0;
    }
    if (options.alignatt) {
        vad_config.stream_interval_ms = 1000;
        std::printf("AlignAtt enabled: 1000 ms snapshots, 20-frame trailing guard.\n");
    }

    SpeechRecognizer recognizer;
    const SttConfig stt_config{
        .language = options.language,
        .vocabulary_hint = options.stt_hint,
        .use_gpu = options.use_gpu,
        .gpu_device = options.gpu_device,
        .audio_context = options.stt_audio_context,
        // 파일은 실제 속도와 상관없이 처리하므로 제한하지 않는다.
        .time_limit_ms = options.input_file.empty() ? LIVE_STT_TIME_LIMIT_MS : 0,
        .alignatt = options.alignatt,
        .alignatt_word_boundaries = options.alignatt_word_boundaries,
    };
    if (!recognizer.init(options.stt_model, stt_config)) {
        std::fprintf(stderr, "Failed to load STT model: %s\n", to_utf8(options.stt_model).c_str());
        return 1;
    }

    std::unique_ptr<Translator> translator;
    TranslatorConfig translator_config{
        .target_language = options.target_language,
        .gpu_layers = options.use_gpu ? options.llm_gpu_layers : 0,
        .gpu_device = options.gpu_device,
    };
    if (!options.glossary.empty() && !read_text_file(options.glossary, translator_config.glossary)) {
        std::fprintf(stderr, "Failed to read glossary file: %s\n", to_utf8(options.glossary).c_str());
        return 1;
    }

    // 브라우저 확장 프로그램이 자막을 받아 갈 로컬 서버. 페어링 코드를 확장 프로그램에 입력해 연결한다.
    const std::string token = load_or_create_pairing_token(pairing_token_path());

    // 확장 프로그램이 보낸 방송 정보는 서버 스레드에서 도착한다. 여기에 보관해 두었다가
    // 번역을 하는 스레드가 다음 발화를 처리하기 전에 적용한다.
    std::mutex context_mutex;
    std::optional<StreamContext> pending_context;
    std::deque<ReceivedChat> pending_chat;  // 아직 번역 맥락으로 쓰지 않은 채팅
    std::string applied_stream_info;        // 번역 지시문에 마지막으로 넣은 방송 설명
    std::mutex settings_mutex;
    std::mutex settings_view_mutex;
    std::mutex settings_save_mutex;
    TranslationSettings pending_settings = saved_settings;
    pending_settings.source_language = options.language;
    pending_settings.target_language = options.target_language;
    pending_settings.translator = options.translator;
    pending_settings.codex_model = options.codex_model;
    pending_settings.claude_model = options.claude_model;
    pending_settings.llm_service = options.llm_service;
    pending_settings.omniroute_url = options.omniroute_url;
    pending_settings.omniroute_model = options.omniroute_model;
    pending_settings.omniroute_key = options.omniroute_key;
    if (pending_settings.deepl_key.empty()) pending_settings.deepl_key = read_environment_variable("DEEPL_API_KEY");
    pending_settings.has_deepl_key = !pending_settings.deepl_key.empty();
    std::atomic<uint64_t> settings_generation{0};

    CliAccounts cli_accounts;
    BrowserAudioInput browser_audio;
    // Only the VAD consumer accesses these; metadata is copied into each recognition job.
    std::string processing_session;
    int64_t processing_ended_at_ms = 0;
    SubtitleServer server;
    const ServerConfig server_config{
        .port = options.port,
        .token = token,
        .on_context =
            [&](StreamContext context) {
                std::lock_guard lock(context_mutex);
                pending_context = std::move(context);
            },
        .on_chat =
            [&](std::vector<ChatMessage> messages) {
                // 채팅을 번역 맥락으로 쓰는 기능은 기본으로 꺼져 있다. 꺼져 있으면 받은 채팅을 버린다.
                if (!options.chat_context) {
                    return;
                }
                std::lock_guard lock(context_mutex);
                for (ChatMessage& message : messages) {
                    std::string line = message.name + ": " + message.text;
                    if (line.size() > MAX_CHAT_LINE_BYTES) {
                        line.resize(MAX_CHAT_LINE_BYTES);
                        // UTF-8 글자 중간에서 잘렸으면 그 글자를 통째로 버린다.
                        while (!line.empty() && (static_cast<unsigned char>(line.back()) & 0xC0) == 0x80) {
                            line.pop_back();
                        }
                        if (!line.empty() && (static_cast<unsigned char>(line.back()) & 0xC0) == 0xC0) {
                            line.pop_back();
                        }
                    }
                    pending_chat.push_back({Clock::now(), std::move(line)});
                }
                while (pending_chat.size() > MAX_PENDING_CHAT) {
                    pending_chat.pop_front();
                }
            },
        .get_settings = [&] {
            std::lock_guard lock(settings_view_mutex);
            return pending_settings;
        },
        .save_settings = [&](const TranslationSettings& settings) {
            std::lock_guard save_lock(settings_save_mutex);
            TranslationSettings previous;
            {
                std::lock_guard view_lock(settings_view_mutex);
                previous = pending_settings;
            }
            const bool compare_toggle = (settings.translator == "compare" && previous.translator == "hybrid") ||
                                        (settings.translator == "hybrid" && previous.translator == "compare");
            if (translator && compare_toggle && settings.source_language == previous.source_language &&
                settings.target_language == previous.target_language && settings.deepl_key == previous.deepl_key) {
                if (!save_translation_settings(settings)) return false;
                static_cast<DraftedTranslator*>(translator.get())->set_compare_mode(settings.translator == "compare");
                {
                    std::lock_guard view_lock(settings_view_mutex);
                    pending_settings = settings;
                }
                settings_generation.fetch_add(1, std::memory_order_release);
                return true;
            }
            std::lock_guard lock(settings_mutex);
            const bool uses_deepl = settings.translator == "deepl" || settings.translator == "hybrid" ||
                                    settings.translator == "compare" || settings.translator == "codex-hybrid" || settings.translator == "remote-hybrid";
            const bool remote_changed = (settings.translator == "remote" || settings.translator == "remote-hybrid") &&
                (settings.llm_service != previous.llm_service || settings.codex_model != previous.codex_model ||
                 settings.claude_model != previous.claude_model || settings.omniroute_url != previous.omniroute_url ||
                 settings.omniroute_model != previous.omniroute_model || settings.omniroute_key != previous.omniroute_key);
            const bool rebuild = remote_changed || !translator || settings.translator != previous.translator ||
                                 settings.target_language != previous.target_language ||
                                 ((settings.translator == "codex" || settings.translator == "codex-hybrid") &&
                                  settings.codex_model != previous.codex_model) ||
                                 (settings.translator == "claude" && settings.claude_model != previous.claude_model) ||
                                 (uses_deepl && (settings.source_language != previous.source_language ||
                                                 settings.deepl_key != previous.deepl_key));
            const bool retarget_local = translator && settings.translator == "local" && previous.translator == "local" &&
                                        settings.target_language != previous.target_language;
            std::unique_ptr<Translator> replacement;
            if (rebuild && !retarget_local) {
                Options requested = options;
                requested.language = settings.source_language;
                requested.target_language = settings.target_language;
                requested.translator = settings.translator;
                requested.deepl_key = settings.deepl_key;
                requested.codex_model = settings.codex_model;
                requested.claude_model = settings.claude_model;
                requested.llm_service = settings.llm_service;
                requested.omniroute_url = settings.omniroute_url;
                requested.omniroute_model = settings.omniroute_model;
                requested.omniroute_key = settings.omniroute_key;
                TranslatorConfig requested_config = translator_config;
                requested_config.target_language = settings.target_language;
                replacement = create_translator(requested, requested_config);
                if (!replacement) return false;
            }
            if (!save_translation_settings(settings)) return false;
            recognizer.set_language(settings.source_language);
            if (retarget_local) {
                static_cast<LlamaTranslator*>(translator.get())->set_target_language(settings.target_language,
                                                                                     applied_stream_info);
            }
            if (replacement) translator = std::move(replacement);
            {
                std::lock_guard view_lock(settings_view_mutex);
                pending_settings = settings;
                pending_settings.has_deepl_key = !settings.deepl_key.empty();
            }
            settings_generation.fetch_add(1, std::memory_order_release);
            return true;
        },
        .get_cli_status = [&](const std::string& provider) { return cli_accounts.status(provider); },
        .connect_cli = [&](const std::string& provider) { return cli_accounts.connect(provider); },
        .browser_audio = &browser_audio,
    };
    if (token.empty() || !server.start(server_config)) {
        std::fprintf(stderr, "Failed to start the local server on port %d.\n", options.port);
        return 1;
    }
    std::printf("Pairing code: %d-%s\n", options.port, token.c_str());

    // Keep settings reachable even when the initial local model takes a long time to load.
    // A settings change wins over this startup request, including one made before the thread starts.
    std::jthread initial_translator_loader([&] {
        if (settings_generation.load(std::memory_order_acquire) != 0) return;
        std::printf("Loading translation backend: %s\n", options.translator.c_str());
        auto initial = create_translator(options, translator_config);
        std::lock_guard save_lock(settings_save_mutex);
        std::lock_guard lock(settings_mutex);
        if (settings_generation.load(std::memory_order_acquire) != 0) return;
        if (!initial) {
            std::fprintf(stderr, "Translation backend failed to load. Select another backend in settings.\n");
            return;
        }
        translator = std::move(initial);
        std::printf("Translation backend ready: %s\n", options.translator.c_str());
    });

    // 인식과 번역은 오디오를 받는 스레드와 따로 돌린다. 인식하는 동안에도 발화 구간을 계속 찾아야
    // 다음 발화의 인식을 제때 미리 시작할 수 있다.
    // 다른 사람(게임 음성, 함께 방송하는 사람)의 말이 앞 문장에 합쳐져 함께 다시 번역되지 않게 목소리를 비교한다.
    VoiceMatcher voice_matcher;
    if (options.voice_match && !voice_matcher.init(options.voice_model)) {
        std::fprintf(stderr, "Failed to load voice model: %s\n", to_utf8(options.voice_model).c_str());
        return 1;
    }

    const bool is_live = options.input_file.empty();
    const bool trace_alignatt = !read_environment_variable("OVERLAY_ALIGNATT_REPLAY_TRACE").empty();
    OpenSentence sentence;
    // 음성 인식에 함께 알려 줄 맥락. 방송 이름과 용어, 직전에 인식한 말.
    std::string stt_names;
    std::deque<std::string> recent_speech;
    uint64_t applied_settings_generation = 0;
    const auto translate_speech = [&](const RecognizedSpeech& speech) {
        std::lock_guard settings_lock(settings_mutex);
        if (speech.audio_session != browser_audio.session()) return;
        if (!translator) return;
        const uint64_t current_settings_generation = settings_generation.load(std::memory_order_acquire);
        if (applied_settings_generation != current_settings_generation || sentence.audio_session != speech.audio_session) {
            sentence = {};
            recent_speech.clear();
            applied_stream_info.clear();
            applied_settings_generation = current_settings_generation;
        }
        const auto to_ms = [](Clock::duration duration) {
            return static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(duration).count());
        };

        std::optional<StreamContext> context;
        {
            std::lock_guard lock(context_mutex);
            context.swap(pending_context);
        }
        if (context) {
            // 방송 화면이 아닌 페이지(목록, 검색 등)에서는 빈 정보가 온다. 그때는 직전 정보를 그대로 둔다.
            const std::string stream_info = build_stream_info(*context);
            if (!stream_info.empty() && stream_info != applied_stream_info) {
                translator->set_stream_info(stream_info);
                applied_stream_info = stream_info;
                std::printf("Stream context: %s\n", stream_info.c_str());
                stt_names = first_characters(context->channel + " " + context->category + " " + context->title,
                                             MAX_STT_NAME_CHARACTERS);
            }
        }

        const std::string& text = speech.text;

        // 다음 발화를 인식할 때 맥락으로 쓰도록 이 발화를 기억해 둔다.
        // 이름을 한 번 맞게 인식하면 뒤에서도 같은 표기로 적고, 앞 이야기에 맞는 낱말을 고를 확률이 올라간다.
        if (!text.empty()) {
            recent_speech.push_back(text);
            if (recent_speech.size() > MAX_STT_RECENT_LINES) {
                recent_speech.pop_front();
            }
        }
        std::string recent;
        for (const std::string& line : recent_speech) {
            recent += (recent.empty() ? "" : " ") + line;
        }
        if (options.stt_context) {
            recognizer.set_context(stt_names, last_characters(recent, MAX_STT_RECENT_CHARACTERS));
        }

        const auto translation_started_at = Clock::now();

        // 이 발화 직전까지 올라온 채팅을 번역의 맥락으로 쓴다. 오래된 채팅은 버리고, 한 번 쓴 채팅은 다시 쓰지 않는다.
        std::vector<std::string> chat;
        {
            std::lock_guard lock(context_mutex);
            for (const ReceivedChat& received : pending_chat) {
                if (translation_started_at - received.received_at <= MAX_CHAT_AGE) {
                    chat.push_back(received.line);
                }
            }
            pending_chat.clear();
        }
        if (chat.size() > MAX_CHAT_LINES) {
            chat.erase(chat.begin(), chat.end() - static_cast<std::ptrdiff_t>(MAX_CHAT_LINES));
        }

        // 앞 구간에서 이어진 말이면 앞 구간과 합쳐서 다시 번역한다. 인식에 실패한 구간은 건너뛴다.
        // 감탄사나 웃음소리만 있는 구간은 앞 문장에 합치지 않고 따로 번역한다. 합쳐서 다시 번역하면 맞던 번역이
        // 바뀌는 일이 있었다. (体力上がるやすごー + ん -> "체력이 오르길 막막해") 뒤에 이어지는 말은 감탄사에 합칠 수 있다.
        const bool is_behind = is_live && translation_started_at - speech.speech_ended_at > MAX_MERGE_LATENESS;
        const bool continues = options.merge_sentences && !is_behind && speech.silence_before_ms < MAX_SENTENCE_GAP_MS &&
                               !text.empty() && !is_japanese_interjection(text) && sentence.fragment_count > 0 &&
                               sentence.fragment_count < MAX_SENTENCE_FRAGMENTS &&
                               sentence.source.size() + text.size() <= MAX_SENTENCE_BYTES;

        // 앞 구간의 끝부분과 이 구간의 앞부분 목소리가 다르면 다른 사람의 말로 보고 합치지 않는다.
        // 목소리 특징을 뽑지 못한 짧은 구간은 비교하지 않고 합친다.
        const size_t edge_samples = static_cast<size_t>(VOICE_EDGE_SECONDS * config.sample_rate * config.channels);
        std::vector<float> head_voice;
        std::vector<float> tail_voice;
        if (options.voice_match && !text.empty()) {
            head_voice = voice_matcher.embed(speech.samples.first(std::min(edge_samples, speech.samples.size())));
            tail_voice = speech.samples.size() <= edge_samples
                             ? head_voice
                             : voice_matcher.embed(speech.samples.last(edge_samples));
        }
        const bool compared = continues && !head_voice.empty() && !sentence.tail_voice.empty();
        const float voice_similarity = compared ? VoiceMatcher::similarity(sentence.tail_voice, head_voice) : 0.0f;
        const bool merges = continues && (!compared || voice_similarity >= SAME_VOICE_SIMILARITY);
        // 번역문이 만들어지는 동안 만들어진 부분부터 자막으로 보낸다. 긴 문장도 첫 낱말은 금방 뜬다.
        // 합친 문장을 다시 번역할 때는, 화면에 떠 있는 앞 구간의 번역보다 길어진 뒤에 바꿔서 자막이 줄었다 늘지 않게 한다.
        std::optional<Clock::time_point> first_shown_at;
        const auto publish_subtitle = [&](const std::string& translation, bool final) {
            // The browser uses source time to schedule subtitles against the delayed media clock.
            if (speech.audio_session != browser_audio.session()) return sentence.subtitle;
            return server.publish({sentence.source, translation, sentence.subtitle, speech.audio_session,
                                   speech.source_ended_at_ms,
                                   is_live ? to_ms(Clock::now() - speech.speech_ended_at) : 0, final});
        };
        const Translator::PartialCallback show_partial = [&](std::string_view partial) {
            if (partial.size() <= sentence.translation.size()) {
                return;
            }
            sentence.translation = partial;
            sentence.subtitle = publish_subtitle(sentence.translation, false);
            if (!first_shown_at) {
                first_shown_at = Clock::now();
            }
        };

        std::string translation;
        if (!text.empty()) {
            if (!merges) {
                sentence = {};
            }
            sentence.audio_session = speech.audio_session;
            // 쉬었다가 이어진 구간 사이는 띄워서 번역 모델이 경계를 알 수 있게 한다.
            // 쉬지 않고 이어진 구간은 일본어처럼 띄어 쓰지 않는 글이면 그대로 붙인다.
            if (!sentence.source.empty() && (speech.silence_before_ms >= vad_config.min_silence_ms ||
                                             static_cast<unsigned char>(sentence.source.back()) < 0x80)) {
                sentence.source += ' ';
            }
            sentence.source += text;
            sentence.chat.insert(sentence.chat.end(), chat.begin(), chat.end());
            if (sentence.chat.size() > MAX_CHAT_LINES) {
                sentence.chat.erase(sentence.chat.begin(),
                                    sentence.chat.end() - static_cast<std::ptrdiff_t>(MAX_CHAT_LINES));
            }
            ++sentence.fragment_count;
            if (!tail_voice.empty()) {
                sentence.tail_voice = std::move(tail_voice);
            }
            translation = translator->translate(sentence.source, sentence.chat, merges,
                                                options.stream_subtitles ? show_partial : Translator::PartialCallback{});
            if (translation.empty()) {
                translation = "[번역 실패] " + sentence.source;
            }
        }
        const auto finished_at = Clock::now();
        if (!translation.empty() && !first_shown_at) {
            first_shown_at = finished_at;
        }

        std::printf("[%.2f s audio | STT %lld ms%s | translation %lld ms | chat %zu",
                    static_cast<double>(speech.samples.size()) /
                        static_cast<double>(config.sample_rate * config.channels),
                    to_ms(speech.recognition_time), speech.started_early ? " (early)" : "",
                    to_ms(finished_at - translation_started_at), chat.size());
        // 앞 구간과의 사이에 빈 시간. 이어진 말인데 합쳐지지 않았을 때 원인을 찾는 데 쓴다.
        if (speech.silence_before_ms != SpeechSegment::NO_PREVIOUS_SEGMENT) {
            std::printf(" | gap %u ms", speech.silence_before_ms);
        }
        if (speech.batched_segments > 1) std::printf(" | batch %zu", speech.batched_segments);
        if (merges) {
            std::printf(" | merged %zu", sentence.fragment_count);
        } else if (continues) {
            std::printf(" | other voice");
        }
        // 앞 구간과 목소리를 비교했으면 그 유사도를 적는다.
        if (compared) {
            std::printf(" | voice %.2f", voice_similarity);
        }
        // 파일은 실제 속도보다 빠르게 처리하므로 지연 시간에 의미가 없다.
        // first는 첫 자막이 뜬 시점, delay는 번역문이 완성된 시점까지의 지연이다.
        if (is_live) {
            if (first_shown_at) {
                std::printf(" | first %lld ms", to_ms(*first_shown_at - speech.speech_ended_at));
            }
            std::printf(" | delay %lld ms", to_ms(finished_at - speech.speech_ended_at));
        }
        std::printf("]\n  %s\n  %s\n", (merges ? sentence.source : text).c_str(), translation.c_str());
        std::fflush(stdout);

        // 완성된 번역문으로 화면의 자막(만들어지던 중의 자막이나 합치기 전 앞 구간의 자막)을 바꾼다.
        if (!translation.empty()) {
            sentence.translation = translation;
            sentence.subtitle = publish_subtitle(translation, true);
            if (trace_alignatt && speech.source_ended_at_ms > 0 && first_shown_at) {
                const auto published_at = Clock::now();
                std::fprintf(stderr, "alignatt_publish %llu %lld %lld %lld\n",
                    static_cast<unsigned long long>(speech.stream_id),
                    static_cast<long long>(speech.source_ended_at_ms),
                    to_ms(*first_shown_at - speech.speech_ended_at),
                    to_ms(published_at - speech.speech_ended_at));
            }
        }
    };
    TranslationWorker translations(translate_speech);
    RecognitionWorker worker(recognizer, [&](const RecognizedSpeech& speech) {
        if (!is_live) { translate_speech(speech); return; }
        bool cli;
        {
            std::lock_guard lock(settings_view_mutex);
            cli = pending_settings.translator == "codex" || pending_settings.translator == "claude" ||
                  pending_settings.translator == "codex-hybrid" ||
                  ((pending_settings.translator == "remote" || pending_settings.translator == "remote-hybrid") &&
                   pending_settings.llm_service != "omniroute");
        }
        // 화자 비교를 켰으면 개별 구간의 목소리를 유지한다.
        translations.set_batching(cli && !options.voice_match);
        translations.submit(speech);
    });

    VadSegmenter vad;
    const VadCallbacks vad_callbacks{
        .on_segment = [&](const SpeechSegment& segment) {
            if (trace_alignatt && processing_ended_at_ms > 0) {
                std::fprintf(stderr, "alignatt_segment %llu %lld\n",
                    static_cast<unsigned long long>(segment.stream_id),
                    static_cast<long long>(processing_ended_at_ms - segment.waited_ms));
            }
            worker.submit(segment, processing_session, processing_ended_at_ms);
        },
        .on_pause = [&](std::span<const float> samples) { worker.begin_early(samples); },
        .on_resume = [&] { worker.cancel_early(); },
        .on_update = [&](const SpeechSegment& segment) {
            worker.submit_update(segment, processing_session, processing_ended_at_ms);
        },
    };
    const bool vad_ready = vad.init(options.vad_model, vad_config, vad_callbacks);
    if (!vad_ready) {
        std::fprintf(stderr, "Failed to load VAD model: %s\n", to_utf8(options.vad_model).c_str());
        return 1;
    }

    if (!is_live) {
        return run_file(options, config, vad, worker);
    }
    const int result = run_live(options, config, vad_config, vad, worker, std::to_string(options.port) + "-" + token,
                                browser_audio, processing_session, processing_ended_at_ms);
    translations.stop();
    // 캡처와 WAV 저장은 run_live에서 끝냈다. Debug 인식 커널이 긴 연산 중이면
    // 작업 스레드 소멸자가 끝날 때까지 기다리므로, 사용자 종료 요청은 여기서 마친다.
    std::fflush(nullptr);
    std::_Exit(result);
}
