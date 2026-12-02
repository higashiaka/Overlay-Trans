#pragma once

#include <filesystem>
#include <memory>
#include <span>
#include <stop_token>
#include <string>

namespace overlay_trans {

struct SttConfig {
    // "ja", "ko", "en" 같은 언어 코드. "auto"면 발화마다 언어를 감지한다.
    std::string language = "auto";
    // 자주 나오는 이름과 용어를 적어 두면 그 표기로 인식될 확률이 올라간다. (UTF-8, 비워 두면 사용하지 않는다.)
    std::string vocabulary_hint;
    // GPU 백엔드(Vulkan)를 포함해 빌드한 경우에만 효과가 있다.
    bool use_gpu = true;
    // 외장 GPU가 여러 개일 때 몇 번째를 쓸지. 내장 GPU는 세지 않는다.
    int gpu_device = 0;
    // whisper는 발화가 짧아도 항상 30초 분량(1500칸, 한 칸에 20ms)을 계산한다. 이 값만큼만 계산하게 줄이면
    // 인식이 그만큼 빨라진다. 발화가 이보다 길면 그 발화에 한해 필요한 만큼 늘린다. 0이면 줄이지 않는다.
    int audio_context = 0;
    // 인식 하나에 쓸 수 있는 최대 시간(ms). 넘으면 그 구간의 인식을 그만두고 빈 문자열을 반환한다. 0이면 제한하지 않는다.
    // 웃음소리 같은 구간에서 whisper가 같은 글자를 되풀이하다 여러 번 다시 시도하면 수십 초가 걸리는 일이 있다.
    uint32_t time_limit_ms = 0;
    bool alignatt = false;
    bool alignatt_word_boundaries = false;
    int alignatt_guard_frames = 20;  // 20ms/frame; trailing 400ms is held until more audio arrives
};

// whisper.cpp로 발화 구간을 텍스트로 변환한다.
class SpeechRecognizer {
public:
    SpeechRecognizer();
    ~SpeechRecognizer();

    SpeechRecognizer(const SpeechRecognizer&) = delete;
    SpeechRecognizer& operator=(const SpeechRecognizer&) = delete;

    bool init(const std::filesystem::path& model_path, const SttConfig& config);

    // 인식할 때 함께 알려 줄 맥락을 정한다. (UTF-8, 비우면 제거)
    // names에는 방송 제목이나 채널 이름처럼 이 방송에 나오는 이름과 용어를, recent에는 직전에 인식한 말을 넣는다.
    // 앞에서 무슨 이야기를 했는지 알면 같은 소리의 다른 낱말 중 맞는 것을 고르고, 이름을 같은 표기로 적을 확률이 올라간다.
    // 다른 스레드에서 transcribe를 하는 중에 불러도 된다.
    void set_context(std::string names, std::string recent);

    // 다음 발화부터 사용할 인식 언어를 바꾼다. 인식 중 호출해도 안전하다.
    void set_language(std::string language);

    // 16kHz 모노 샘플을 UTF-8 텍스트로 변환한다. 실패하면 빈 문자열을 반환한다.
    // stop으로 중단을 요청하면 하던 계산 단계까지만 마치고 빈 문자열을 반환한다.
    std::string transcribe(std::span<const float> samples, std::stop_token stop = {});

    // Cumulative snapshots of one bounded VAD utterance. Returns newly committed text only.
    // final releases the held suffix. Call only from the recognition thread.
    std::string transcribe_incremental(std::span<const float> samples, uint64_t stream_id,
                                      bool final, std::stop_token stop = {});
    bool alignatt_enabled() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::string transcribe_impl(std::span<const float> samples, std::stop_token stop, bool streaming, bool final);
};

}  // namespace overlay_trans
