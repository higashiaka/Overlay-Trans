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
2. **현재 구현 — 음성 인식:** `speech/`에 수정하지 않은 upstream whisper.cpp v1.8.2를 SHA256 검증 다운로드로 독립 연결했다. 지정한 모델로 최대 30초 WAV를 인식하고 선택적으로 Vulkan을 사용한다. 기존 AlignAtt 수정은 가져오지 않는다.
3. **번역** — DeepL 초안과 외부 LLM 보정을 지원한다. [실시간 설정](live.md)을 참고한다.
4. **현재 구현 — 자막 전달·표시:** `subtitle/`에 원문·번역문과 SRT 출력을 두고 `network/`의 루프백 전용 인증 통신으로 새 JavaScript 확장에 전달한다. 서버·클라이언트 연결 및 DOM 렌더링은 자동 검증했다. 확장 설치 후 실제 화면 검증은 남아 있다.
5. **실시간 입력:** 탭 PCM 입력, RMS 기반 구간 분리, 세션 수명 관리와 인식·번역 분리를 구현했다. 이후 Windows 루프백을 연결한다.

화자 구분, 재생 지연, GPU 최적화, 트레이, 설치·배포는 첫 경로에 포함하지 않는다. sherpa-onnx와 기존 자동 배포 설정은 연결하지 않는다.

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

언어는 `ja`, `ko`, `en` 같은 Whisper 언어 코드 또는 `auto`다. `.en` 모델은 영어만 인식하며 `en` 또는 `auto`만 허용한다. 출력은 UTF-8 원문이며 라이브러리 진단은 stderr로 나온다. 정상 인식은 종료 코드 0, 파일·모델·인식 오류는 1, 명령 사용 오류는 2다. 무음의 빈 결과는 오류로 간주하지 않는다. 모델은 명령 실행마다 한 번 로드한다. GPU 사용은 아래 Vulkan 절차를 따른다.

외부 의존성 없이 WAV·SRT 기능만 빌드하려면 별도 빌드 디렉터리에 `-DOVERLAYTRANS_ENABLE_SPEECH=OFF -DOVERLAYTRANS_ENABLE_API_TRANSLATION=OFF -DOVERLAYTRANS_ENABLE_SERVER=OFF`를 지정한다.

실제 모델을 사용하는 선택적 CTest는 다음과 같이 활성화한다. 영어 인식 가능한 모델과 upstream의 JFK 샘플을 사용하며 `fellow Americans`가 출력되는지 검사한다.

```powershell
cmake -S . -B out/rewrite -DOVERLAYTRANS_TEST_SPEECH_MODEL=C:/absolute/path/to/ggml-tiny.en-q5_1.bin
cmake --build out/rewrite --config Release
ctest --test-dir out/rewrite -C Release --output-on-failure
```

2026-12-08 Windows x64 Release 검증: 입력 검증 테스트와 실제 JFK 인식을 통과했다. 검증 모델은 [ggml-tiny.en-q5_1.bin](https://huggingface.co/ggerganov/whisper.cpp/blob/main/ggml-tiny.en-q5_1.bin), SHA256 `c77c5766f1cef09b6b7d47f21b546cbddd4157886b3b5d6d4f709e91e66c7c2b`다. 이는 영어 연결 검증이며 일본어 방송 정확도나 실시간 성능 검증은 아니다.

## 외부 번역 API

실시간 전용 `@hybrid`의 옵션, 추가 전송 정보와 장애 정책은 [실시간 사용 안내](live.md)를 참고한다. 아래 두 단일 제공자와 별도로 선택할 수 있다.

Windows 기본 빌드에서 `'@deepl'` 또는 `'@openai'`를 지정할 수 있다. `translate`, `subtitle`, `serve`, `live`가 같은 선택자를 받는다. API 키는 서버를 실행하는 프로세스의 환경 변수로 설정한다. 확장에는 서버가 출력한 포트와 페어링 토큰만 입력한다.

| 선택자 | API 키 환경 변수 | 대상 언어 예시 |
| --- | --- | --- |
| `'@deepl'` | `DEEPL_API_KEY` | `KO`, `JA`, `EN-US` |
| `'@openai'` | `OPENAI_API_KEY` | `Korean`, `Japanese`, `English` |

DeepL은 `:fx` 키에 Free 엔드포인트를 사용한다. OpenAI는 Responses API의 `gpt-5.4-mini`를 기본으로 사용하며 `OPENAI_TRANSLATION_MODEL`로 모델을 지정할 수 있다. 음성 인식과 오디오 처리는 로컬에서 이루어지고, 인식한 텍스트만 선택한 제공자에 전송된다. 실시간 모드에서 외부 API는 확정 발화만 번역한다. 요청은 사용 중인 API 계정의 할당량과 과금에 반영된다. 요청이 실패하면 서버 콘솔에 오류가 표시된다.

## Vulkan에서 Whisper 실행

Vulkan SDK를 설치하고 CMake 구성에 `-DGGML_VULKAN=ON`을 추가한다.

```powershell
cmake -S . -B out/gpu-api -G "Visual Studio 17 2022" -A x64 -DGGML_VULKAN=ON
cmake --build out/gpu-api --config Release
$env:OVERLAYTRANS_WHISPER_GPU = '0'
./out/gpu-api/Release/overlaytrans.exe live core/models/ggml-base.bin '@deepl' ja KO 8765
# 또는
./out/gpu-api/Release/overlaytrans.exe live core/models/ggml-base.bin '@openai' ja Korean 8765
```

Ninja 단일 구성 빌드에서는 실행 파일이 `out/gpu-api/overlaytrans.exe`에 있다. GPU 인덱스는 0부터 시작한다. Whisper 시작 로그에서 선택한 장치를 확인할 수 있다. `OVERLAYTRANS_WHISPER_GPU`를 설정하지 않으면 Whisper는 CPU를 사용한다.

## 이중 언어 자막 파일

```powershell
./out/rewrite/Release/overlaytrans.exe subtitle path/to/whisper.bin '@deepl' path/to/input.wav en Korean path/to/output.srt
```

WAV 읽기 → 실제 인식 → 실제 번역 → UTF-8 SRT 저장을 한 명령으로 실행한다. 전체 녹음을 0초부터 녹음 길이까지의 단일 큐로 만들고 원문·번역문을 각각 한 줄로 기록한다. 파일 명령은 문장별 시간 정렬을 제공하지 않는다. 실시간 자막은 아래 live 명령을 사용한다. 모델 처리에 성공한 뒤에만 출력 파일을 열며, 지정한 기존 파일은 덮어쓴다. 음성 인식 결과가 비어 있거나 번역이 실패하면 출력하지 않는다.

두 실제 모델 테스트 옵션을 모두 지정하고 Python 3가 있으면 `subtitle.pipeline_smoke`가 함께 등록된다. upstream JFK 앞 3초를 사용해 녹음 길이, 원문·한국어 번역문, 실제 SRT 파일과 실패 시 기존 출력 보존을 검증한다. tiny.en은 이 구간에서 `And so am I fellow Americans.`로 오인식했고 소형 번역 모델도 내용을 축약했다. 연결 성공을 정확도 검증으로 해석하지 않는다. 전체 JFK 녹음은 검증용 Qwen 0.5B가 출력 토큰 상한에 도달하여 오류로 종료됐다.

## 로컬 자막 전달

Windows 기본 빌드는 독립적으로 내려받은 cpp-httplib v0.70.0 헤더를 해시로 검증해 사용한다. 시스템 라이브러리는 Winsock과 토큰 생성용 BCrypt만 추가한다. `-DOVERLAYTRANS_ENABLE_SERVER=OFF`로 끌 수 있다.

```powershell
./out/rewrite/Release/overlaytrans.exe serve path/to/whisper.bin '@deepl' path/to/input.wav en Korean 8765
```

인식·번역에 성공하면 `127.0.0.1`에 서버를 열고 `port=8765 token=...`을 출력한다. 0번 포트를 지정하면 빈 포트를 고른다. 종료는 Ctrl+C다. 토큰은 실행마다 새로 만들며 파일에 저장하지 않는다.

`GET /v1/subtitle`에 `Authorization: Bearer TOKEN`을 보내면 다음 필드의 UTF-8 JSON을 반환한다.

```json
{"version":1,"source":"original text","translation":"translated text","duration_ms":3000}
```

토큰 누락·불일치는 401, `Host`가 실제 `127.0.0.1:PORT`와 다르면 403이다. 응답은 캐시하지 않고 웹페이지에 CORS 접근을 열지 않는다. 이 명령은 한 녹음의 완성된 자막 하나를 제공한다. Python 3가 있으면 인증, Host, JSON 이스케이프를 검증하는 독립 네트워크 테스트가 등록된다.

2026-12-08 Windows x64에서 실제 모델로 앞 3초 WAV를 처리한 뒤 발급된 토큰으로 자막 JSON을 받는 경로를 확인했다. 검증용 서버 프로세스는 테스트 종료 시 닫았다.

## 브라우저 탭 실시간 자막

CMake 빌드는 빌드 디렉터리 아래 `extension/`에 압축 해제 확장을 조립한다. 예를 들어 `out/rewrite/extension/`이다. Chrome 116 이상에서 `chrome://extensions`의 개발자 모드를 켜고 이 폴더를 로드한다. 이미 설치했다면 확장 관리 화면에서 새로고침한다.

```powershell
./out/rewrite/Release/overlaytrans.exe live path/to/whisper.bin '@deepl' ja Korean 8765
```

Ninja 단일 구성 빌드에서는 실행 파일이 `out/rewrite/overlaytrans.exe`에 있다. 두 모델을 로드한 뒤 서버가 포트와 연결 토큰을 출력한다. 영상이 재생되는 탭에서 확장 팝업에 두 값을 입력하고 **실시간 시작**을 누른다. 팝업을 닫아도 자막을 표시하며, **중지**를 누르거나 탭을 새로고침·닫으면 캡처가 끝난다. `serve` 명령을 사용한 경우 팝업의 **녹음 자막 표시**를 누른다.

확장은 현재 탭의 재생음을 복원하면서 16 kHz 모노 PCM을 100ms 프레임으로 루프백 서버에 연속 전송한다. 서버는 Whisper 모델과 선택한 로컬 번역 모델을 메모리에 유지하고, 오디오 수신과 별도로 음성 인식·번역을 실행한다. 약 0.5초간 무음이 이어지면 확정 자막을 만든다. 로컬 번역에서는 발화가 이어지는 동안에도 중간 자막을 갱신한다. 입력 길이의 상한은 한 발화당 25초다. 지연은 발화 속도와 CPU·모델 속도에 따라 달라지며, 음성 인식과 번역은 별도 작업 스레드에서 실행한다. 확정 발화는 전송 대기까지 최대 8개를 순서대로 처리한다. [처리 지연과 누락 정책 및 측정 방법](phase1.md)을 참고한다. 탭은 한 번에 하나만 캡처할 수 있다.

`GET /v1/live`로 연결을 확인하고, `POST /v1/live/start`로 세션을 연다. 이후 `X-Overlay-Session`을 포함한 `POST /v1/live`로 3,200바이트의 little-endian signed PCM16을 보낸다. 자막이 있으면 녹음 경로와 같은 JSON을 반환하고, 처리 중에는 204를 반환한다. `DELETE /v1/live`로 세션을 끝낸다. 모든 요청에는 기존 포트·Host 검사와 연결 토큰 인증이 적용된다.

## 브랜치 단위

각 단계는 앞선 기능 브랜치의 커밋 위에서 별도 브랜치로 진행한다. 각 브랜치를 검증·커밋·푸시하고 PR의 대상은 모두 `dev`로 둔다. WAV 입력 → 음성 인식 → 번역 제공자 → SRT 생성 → 자막 통신 → 확장 표시 순서로 일반 merge한다. `main`과 기존 태그는 유지한다.
