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
3. **현재 구현 — 번역:** `translation/`에 upstream llama.cpp b6666을 독립 연결했다. GGUF instruction 모델의 채팅 템플릿을 사용해 CPU에서 단일 요청을 번역한다. Whisper와 ggml 0.9.4를 공유하며 기존 소스나 하위 모듈을 참조하지 않는다.
4. **현재 구현 — 자막 전달·표시:** `subtitle/`에 원문·번역문과 SRT 출력을 두고 `network/`의 루프백 전용 인증 통신으로 새 JavaScript 확장에 전달한다. 서버·클라이언트 연결 및 DOM 렌더링은 자동 검증했다. 확장 설치 후 실제 화면 검증은 남아 있다.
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

외부 의존성 없이 WAV·SRT 기능만 빌드하려면 별도 빌드 디렉터리에 `-DOVERLAYTRANS_ENABLE_SPEECH=OFF -DOVERLAYTRANS_ENABLE_TRANSLATION=OFF -DOVERLAYTRANS_ENABLE_SERVER=OFF`를 지정한다.

실제 모델을 사용하는 선택적 CTest는 다음과 같이 활성화한다. 영어 인식 가능한 모델과 upstream의 JFK 샘플을 사용하며 `fellow Americans`가 출력되는지 검사한다.

```powershell
cmake -S . -B out/rewrite -DOVERLAYTRANS_TEST_SPEECH_MODEL=C:/absolute/path/to/ggml-tiny.en-q5_1.bin
cmake --build out/rewrite --config Release
ctest --test-dir out/rewrite -C Release --output-on-failure
```

2026-12-08 Windows x64 Release 검증: 입력 검증 테스트와 실제 JFK 인식을 통과했다. 검증 모델은 [ggml-tiny.en-q5_1.bin](https://huggingface.co/ggerganov/whisper.cpp/blob/main/ggml-tiny.en-q5_1.bin), SHA256 `c77c5766f1cef09b6b7d47f21b546cbddd4157886b3b5d6d4f709e91e66c7c2b`다. 이는 영어 연결 검증이며 일본어 방송 정확도나 실시간 성능 검증은 아니다.

## 로컬 번역

번역 빌드는 [upstream llama.cpp b6666](https://github.com/ggml-org/llama.cpp/tree/b6666)을 SHA256 검증 다운로드하여 정적으로 연결한다. 별도 네트워크 제공자나 API 키는 사용하지 않는다. 실행에는 채팅 템플릿을 포함한 instruction GGUF 모델을 직접 지정한다. 모델 가중치는 Git에 포함하지 않는다.

```powershell
./out/rewrite/Release/overlaytrans.exe translate path/to/model.gguf path/to/utf8-text.txt Korean
```

입력 파일은 UTF-8, 최대 4096바이트이며 대상 언어는 `Korean`, `Japanese`, `English` 같은 영문 이름이다. 모델은 요청마다 한 번 로드하고 대화 기록은 유지하지 않는다. 컨텍스트는 2048토큰, 생성 상한은 256토큰이며 상한에 도달하면 부분 번역을 반환하지 않고 실패한다. 빈 입력·빈 출력·지원하지 않는 채팅 템플릿·모델 로딩 실패도 오류로 처리한다. 모델이 내놓는 번역의 정확도는 별도 평가가 필요하다.

선택적 실제 번역 테스트는 `-DOVERLAYTRANS_TEST_TRANSLATION_MODEL=C:/absolute/path/to/instruction.gguf`로 켠다. `Hello.`의 한국어 번역에 `안녕`이 포함되는지 검사하는 연결 확인용 테스트다. 일반 CTest는 모델 다운로드 없이 입력 검증을 실행한다.

2026-12-08 Windows x64 Release에서 [Qwen2.5-0.5B-Instruct Q4_K_M](https://huggingface.co/Qwen/Qwen2.5-0.5B-Instruct-GGUF)으로 실제 한국어 번역 테스트를 통과했다. 검증 파일 SHA256은 `74a4da8c9fdbcd15bd1f6d01d621410d31c6fc00986f5eb687824e7b93d7a9db`이며 공식 저장소의 LFS 해시와 대조했다. 이 소형 모델은 연결 검증용이며 방송 번역 품질을 보장하는 기본 모델로 지정하지 않는다. Whisper와 함께 활성화한 빌드 및 번역만 활성화한 빌드도 검증했다.

## 이중 언어 자막 파일

```powershell
./out/rewrite/Release/overlaytrans.exe subtitle path/to/whisper.bin path/to/translation.gguf path/to/input.wav en Korean path/to/output.srt
```

WAV 읽기 → 실제 인식 → 실제 번역 → UTF-8 SRT 저장을 한 명령으로 실행한다. 전체 녹음을 0초부터 녹음 길이까지의 단일 큐로 만들고 원문·번역문을 각각 한 줄로 기록한다. 문장별 시간 정렬이나 실시간 자막은 아직 구현하지 않았다. 모델 처리에 성공한 뒤에만 출력 파일을 열며, 지정한 기존 파일은 덮어쓴다. 음성 인식 결과가 비어 있거나 번역이 실패하면 출력하지 않는다.

두 실제 모델 테스트 옵션을 모두 지정하고 Python 3가 있으면 `subtitle.pipeline_smoke`가 함께 등록된다. upstream JFK 앞 3초를 사용해 녹음 길이, 원문·한국어 번역문, 실제 SRT 파일과 실패 시 기존 출력 보존을 검증한다. tiny.en은 이 구간에서 `And so am I fellow Americans.`로 오인식했고 소형 번역 모델도 내용을 축약했다. 연결 성공을 정확도 검증으로 해석하지 않는다. 전체 JFK 녹음은 검증용 Qwen 0.5B가 출력 토큰 상한에 도달하여 오류로 종료됐다.

## 로컬 자막 전달

Windows 기본 빌드는 독립적으로 내려받은 cpp-httplib v0.70.0 헤더를 해시로 검증해 사용한다. 시스템 라이브러리는 Winsock과 토큰 생성용 BCrypt만 추가한다. `-DOVERLAYTRANS_ENABLE_SERVER=OFF`로 끌 수 있다.

```powershell
./out/rewrite/Release/overlaytrans.exe serve path/to/whisper.bin path/to/translation.gguf path/to/input.wav en Korean 8765
```

인식·번역에 성공하면 `127.0.0.1`에 서버를 열고 `port=8765 token=...`을 출력한다. 0번 포트를 지정하면 빈 포트를 고른다. 종료는 Ctrl+C다. 토큰은 실행마다 새로 만들며 파일에 저장하지 않는다.

`GET /v1/subtitle`에 `Authorization: Bearer TOKEN`을 보내면 다음 필드의 UTF-8 JSON을 반환한다.

```json
{"version":1,"source":"original text","translation":"translated text","duration_ms":3000}
```

토큰 누락·불일치는 401, `Host`가 실제 `127.0.0.1:PORT`와 다르면 403이다. 응답은 캐시하지 않고 웹페이지에 CORS 접근을 열지 않는다. 서버는 한 녹음의 완성된 자막 하나만 제공한다. 오디오 업로드·스트리밍·여러 세션은 아직 없다. Python 3가 있으면 인증, Host, JSON 이스케이프를 검증하는 독립 네트워크 테스트가 등록된다.

2026-12-08 Windows x64에서 실제 모델로 앞 3초 WAV를 처리한 뒤 발급된 토큰으로 자막 JSON을 받는 경로를 확인했다. 검증용 서버 프로세스는 테스트 종료 시 닫았다.

## 브라우저 확장

CMake 빌드는 `${빌드_디렉터리}/extension/`에 압축 해제 확장을 조립한다. 예를 들어 `out/rewrite/extension/`이다. 확장 진입점·팝업은 `command/extension/`, 통신 클라이언트는 `network/extension/`, 오버레이는 `subtitle/extension/`에 둔다. 소스 디렉터리를 직접 확장으로 로드하지 않는다.

1. Chrome 또는 Chromium 계열 브라우저의 확장 관리 화면에서 개발자 모드를 켜고 빌드된 `extension/` 폴더를 압축 해제 확장으로 로드한다.
2. 앱의 `serve` 명령으로 짧은 녹음 자막을 만든다.
3. 일반 HTTP(S) 페이지에서 확장 팝업을 열고 앱이 표시한 포트·토큰을 입력한다.
4. **자막 표시**를 누르면 원문·번역문을 현재 페이지 아래에 표시한다. **숨기기**로 제거한다.

한 번 완성된 녹음 자막을 수동으로 조회하는 미리보기다. 자동 폴링, 동영상 시간 동기화, 전체 화면, 탭 오디오 캡처는 아직 지원하지 않는다. 페이지 이동 뒤에는 다시 표시해야 한다. 토큰은 확장 저장소에 기록하지 않으며 앱을 다시 실행하면 새 토큰을 입력한다. `activeTab`·`scripting`과 `127.0.0.1` 호스트 권한만 사용한다. [Chrome의 확장 통신 지침](https://developer.chrome.com/docs/extensions/develop/concepts/network-requests)에 따라 서비스 워커에서 요청하며, 오버레이에는 받은 문자열을 `textContent`로 표시한다.

Node.js 18 이상이 있으면 CTest의 `browser.extension`이 입력·응답 검증, 네이티브 서버 연결, 팝업→워커→탭 전달, 반복 주입·교체·숨기기 및 HTML 문자열의 텍스트 표시를 검사한다. 가짜 DOM과 Chrome API를 사용하는 자동 테스트는 실제 설치·레이아웃 검증을 대체하지 않는다. 이번 환경에서는 브라우저 연결 호스트가 없고 Windows 브라우저 창 연결도 반복 실패하여 실제 확장 설치·화면 확인을 완료하지 못했다.

## 브랜치 단위

각 단계는 앞선 기능 브랜치의 커밋 위에서 별도 브랜치로 진행한다. 각 브랜치를 검증·커밋·푸시하고 PR의 대상은 모두 `dev`로 둔다. WAV 입력 → 음성 인식 → 번역 제공자 → SRT 생성 → 자막 통신 → 확장 표시 순서로 일반 merge한다. `main`과 기존 태그는 유지한다.
