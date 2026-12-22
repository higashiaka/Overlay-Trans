# 최소 동작 경로

## 확인한 기존 동작

`legacy/`는 읽기 전용 참고 자료로만 조사했다. 새 빌드는 이 디렉터리를 참조하지 않는다.

- 확장 Manifest V3의 tabCapture와 viewer AudioWorklet이 탭 소리를 수집한다.
- 앱은 브라우저의 16kHz 모노 PCM을 로컬 HTTP의 오디오 세션 API로 받는다. Windows 루프백과 파일 입력도 있다.
- 음성 구간 처리 후 whisper.cpp가 인식하고, llama.cpp 로컬 모델이나 DeepL·OmniRoute·CLI 제공자가 번역한다.
- 확장은 인증 토큰으로 `/v1/subtitles`를 조회하여 영상 위에 자막을 표시한다.
- 이전 CMake는 C++20, MSVC, Windows SDK, CPU 및 선택적 Vulkan/OpenCL 백엔드를 사용했다.
- miniaudio는 캡처, cpp-httplib/JSON은 통신, sherpa-onnx는 화자 임베딩에 사용됐다. HTTP/JSON을 llama.cpp 내부 사본에서 가져오는 결합도 있었다.
- 기존 자료의 모델 예시는 Whisper large-v3-turbo 양자화 모델, Silero VAD, Gemma 3 1B다. 모델 선택과 성능 검증을 새 구현 완료로 간주하지 않는다.

## 구현 순서와 완료 기준

첫 경로는 짧은 녹음 파일 → 원문 → 번역문 → 확장 자막이다. C++ Windows 앱, JavaScript 확장, CMake를 유지한다. 기능 폴더에 구현과 인터페이스를 함께 두고 필요가 생길 때만 추상화를 추가한다.

1. **현재 구현:** 16kHz 모노 PCM16 WAV(최대 30초)를 정규화된 float 샘플로 읽는 명령. 잘린 파일, 지원하지 않는 형식, RIFF 경계 및 입력 상한을 검사한다. 자동 테스트는 메모리에서 데이터를 만들어 로컬 녹음에 의존하지 않는다.
2. **현재 구현 — 음성 인식:** `speech/`에 수정하지 않은 upstream whisper.cpp v1.8.2를 SHA256 검증 다운로드로 독립 연결했다. 지정한 모델로 최대 30초 WAV를 CPU 인식한다. 기존 AlignAtt 수정은 가져오지 않는다.
3. **번역:** `translation/`에 제공자 하나를 연결한다. 우선 기존 로컬 모델 경로의 llama.cpp·GGUF 적용을 검증한다. 실제 번역 전후 출력이 확인될 때 다음 단계로 간다. 가짜 결과를 번역 성공으로 처리하지 않는다.
4. **자막 전달·표시:** `subtitle/`에 원문·번역문을 두고 `network/`의 루프백 전용 인증 통신을 통해 새 JavaScript 확장에 전달한다. 웹페이지 표시까지 실제로 확인한다. HTTP/JSON 의존성은 독립적으로 선택·고정한다.
5. **실시간 입력:** 파일 경로 검증 후 `audio/`에 탭 PCM 입력과 세션 수명을, `speech/`에 구간 처리를 추가한다. 이후 Windows 루프백을 연결한다.

화자 구분, 재생 지연, GPU 최적화, 다중 번역 제공자, 트레이, 설치·배포는 첫 경로에 포함하지 않는다. sherpa-onnx와 기존 자동 배포 설정은 연결하지 않는다.

## 현재 빌드와 실행

Visual Studio 2022 C++ Build Tools와 CMake 3.21 이상이 필요하다. 기존 `build/` 캐시는 사용하지 않는다.

```powershell
cmake -S . -B out/rewrite -G "Visual Studio 17 2022" -A x64
cmake --build out/rewrite --config Release
ctest --test-dir out/rewrite -C Release --output-on-failure
./out/rewrite/Release/overlaytrans.exe inspect-wav path/to/short-16khz-mono-pcm16.wav
```

`inspect-wav`는 샘플 수와 길이를 출력한다. 입력 변환은 자동 수행하지 않으며 다른 WAV 형식은 명확한 오류로 거절한다.

## 음성 인식

기본 빌드는 [upstream whisper.cpp v1.8.2](https://github.com/ggml-org/whisper.cpp/tree/v1.8.2)를 새로 내려받아 정적으로 연결한다. 최초 구성에는 인터넷이 필요하다. 다운로드·빌드 위치는 `out/rewrite/_deps/`이며 `legacy/`를 사용하지 않는다. 모델은 저장소에 포함하지 않는다.

```powershell
./out/rewrite/Release/overlaytrans.exe transcribe path/to/ggml-model.bin path/to/input.wav ja
```

언어는 `ja`, `ko`, `en` 같은 Whisper 언어 코드 또는 `auto`다. `.en` 모델은 영어만 인식하며 `en` 또는 `auto`만 허용한다. 출력은 UTF-8 원문이며 라이브러리 진단은 stderr로 나온다. 정상 인식은 종료 코드 0, 파일·모델·인식 오류는 1, 명령 사용 오류는 2다. 무음의 빈 결과는 오류로 간주하지 않는다. 모델은 명령 실행마다 한 번 로드한다. 현재 GPU, 스트리밍, 번역은 지원하지 않는다.

외부 의존성 없이 WAV 기능만 빌드하려면 별도 빌드 디렉터리에 `-DOVERLAYTRANS_ENABLE_SPEECH=OFF`를 지정한다.

실제 모델을 사용하는 선택적 CTest는 다음과 같이 활성화한다. 영어 인식 가능한 모델과 upstream의 JFK 샘플을 사용하며 `fellow Americans`가 출력되는지 검사한다.

```powershell
cmake -S . -B out/rewrite -DOVERLAYTRANS_TEST_SPEECH_MODEL=C:/absolute/path/to/ggml-tiny.en-q5_1.bin
cmake --build out/rewrite --config Release
ctest --test-dir out/rewrite -C Release --output-on-failure
```

2026-12-08 Windows x64 Release 검증: 입력 검증 테스트와 실제 JFK 인식을 통과했다. 검증 모델은 [ggml-tiny.en-q5_1.bin](https://huggingface.co/ggerganov/whisper.cpp/blob/main/ggml-tiny.en-q5_1.bin), SHA256 `c77c5766f1cef09b6b7d47f21b546cbddd4157886b3b5d6d4f709e91e66c7c2b`다. 이는 영어 연결 검증이며 일본어 방송 정확도나 실시간 성능 검증은 아니다.

## 브랜치 단위

각 단계는 앞선 기능 브랜치의 커밋 위에서 별도 브랜치로 진행한다. 각 브랜치를 검증·커밋·푸시하고 PR의 대상은 모두 `dev`로 둔다. WAV 입력 → 음성 인식 → 번역 제공자 → 자막 통신 → 확장 표시 순서로 일반 merge한다. `main`과 기존 태그는 유지한다.
