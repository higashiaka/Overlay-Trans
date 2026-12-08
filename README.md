# OverLay-Trans (가칭)

해외 스트리머 방송의 언어 장벽을 무너뜨리는 **온디바이스 실시간 AI 자막/번역 애플리케이션**, OverLay-Trans의 저장소입니다.

## 목차

1. [프로젝트 소개](#1-프로젝트-소개)
2. [기술 스택](#2-기술-스택)
3. [단계별 개발 순서 (로드맵)](#3-️-단계별-개발-순서-로드맵)
4. [프로젝트 폴더 구조](#4-프로젝트-폴더-구조)
5. [개발 컨벤션](#5--개발-컨벤션)
6. [Git 브랜치 및 커밋 전략](#6-git-브랜치-및-커밋-전략)
7. [PR 및 코드 리뷰 규칙 (Pn 룰)](#7-pr-및-코드-리뷰-규칙-pn-룰)
8. [빌드 및 실행 방식](#8-빌드-및-실행-방식)
9. [추후 지원 예정 (현재 범위 제외)](#9-추후-지원-예정-현재-범위-제외)

---

## 1. 프로젝트 소개

- **앱 이름**: OverLay-Trans
- **한 줄 설명**: 스트리머 방송의 시스템 오디오를 캡처하여 실시간 온디바이스 STT 및 경량 LLM 번역을 거쳐, 브라우저의 방송 영상 위에 자막을 띄우는 오버레이 번역 서비스입니다.
- **서비스 목표**: 서버 통신 비용 없이 C/C++ 기반 100% 온디바이스 구동을 목표로 하며, 인터넷 방송 특유의 신조어와 화자 분리(Diarization) 맥락을 반영하여 시청자에게 완벽한 몰입감을 제공합니다.
- **개발 형태**: 1인 개발 (기획부터 C++ 코어, 오버레이 UI까지 전 영역 단독 진행)

## 2. 기술 스택

Windows x64 온디바이스 구동을 기준으로 한 기술 스택입니다. 핵심 로직은 플랫폼 독립적인 C++ 코어로 분리해 추후 다른 아키텍처·플랫폼으로 확장할 수 있도록 합니다.

| 분류 | 기술 스택 | 상세 환경 / 주요 라이브러리 |
| --- | --- | --- |
| Core Language | C++20 | 핵심 비즈니스 로직 및 AI 추론 엔진 구동 |
| VAD | Silero VAD | whisper.cpp 내장 VAD 사용 (발화 구간 검출) |
| STT Engine | whisper.cpp | 온디바이스 음성 인식 |
| LLM Engine | llama.cpp | GGUF 경량 모델 기반 문맥 번역 |
| 번역 API (선택) | DeepL API (WinHTTP) | `--translator hybrid`로 켜면 DeepL 번역을 참고해 로컬 모델이 번역. `deepl`은 DeepL만으로 번역. 기본은 로컬 번역 |
| 목소리 비교 | sherpa-onnx | 앞뒤 발화의 목소리 특징(3D-Speaker CAM++)을 비교해 다른 사람의 말은 합치지 않음. 빌드할 때 공식 배포 바이너리를 내려받음 |
| GPU 가속 | Vulkan (`ggml-vulkan`) | Radeon(x86_64) 데스크톱 GPU 백엔드. STT/LLM을 CPU와 GPU 중 어디에 둘지는 벤치마크로 결정 |
| Audio Capture | miniaudio (WASAPI) | Windows 루프백 캡처 (16kHz 모노) |
| 자막 표시 | 브라우저 확장 프로그램 (Manifest V3) | 앱의 로컬 서버에서 자막을 받아 방송 영상 위에 표시 (트위치, 유튜브) |
| 배포 | Inno Setup, GitHub Actions | 태그를 올리면 Windows 설치 프로그램을 빌드해 릴리즈 초안에 등록 |
| Target Architecture | x86_64 (Windows) | 라데온 x64 데스크톱 |
| Build System | CMake (아키텍처별 프리셋) | C++ 라이브러리 관리 및 빌드 |

## 3. 🗺️ 단계별 개발 순서 (로드맵)

프로젝트는 Windows x64에서 코어 엔진과 오버레이를 구현·검증하는 **Phase 1**을 진행합니다. Windows ARM64와 Android는 현재 범위에서 제외했으며, 계획은 [9. 추후 지원 예정](#9-추후-지원-예정-현재-범위-제외)에 정리했습니다.

### Phase 1: Windows Core Development (구현 및 검증)

> 개발/검증은 x64 라데온 데스크톱 환경에서 진행합니다.

- **Step 0: 빌드 환경 구성**
  - x64(MSVC) CMake 프리셋(`CMakePresets.json`) 작성 — 아키텍처별 프리셋 구조로 두어 추후 프리셋 추가만으로 확장할 수 있게 구성
  - ggml Vulkan 백엔드(`ggml-vulkan`) 빌드 옵션 구성 및 라데온(x64)에서 동작 확인
  - CI 없이 로컬에서 빌드를 검증하는 체크리스트 작성 (1인 개발 환경 고려)
- **Step 1: 오디오 루프백 캡처**
  - `IMMDeviceEnumerator` / `IAudioClient`를 공유 모드(Shared Mode) + 루프백(Loopback) 플래그로 초기화
  - `miniaudio.h` 디바이스 콜백에서 PCM 프레임 수신 및 포맷 변환 (float32 ↔ int16)
  - whisper.cpp 입력에 맞춘 16kHz 모노 변환
  - Lock-free 고리형 버퍼(Ring Buffer) 구현 및 오버플로우 정책 정의
  - 디버깅용 raw PCM/WAV 덤프 로깅 기능 추가
  - 검증: 캡처 지연 시간 및 샘플 드랍(drop) 유무 측정
- **Step 2: VAD 및 슬라이딩 윈도우 구현**
  - whisper.cpp 서브모듈 연동 (VAD와 STT가 함께 사용)
  - Silero VAD 적용 (whisper.cpp 내장 VAD, 모델 파일은 `core/models/`에 보관)
  - 슬라이딩 윈도우 크기/오버랩 정의
  - 발화 시작(Speech Onset)/종료(Speech Offset) 감지 및 무음 구간 트리밍
  - 게임 효과음/BGM 오탐 방지를 위한 임계값(threshold) 튜닝
  - 검출된 발화 세그먼트를 STT 큐로 전달하는 파이프라인 연결
- **Step 3: whisper.cpp 통합 (STT)**
  - whisper.cpp STT 빌드 설정 (CPU 프리셋 `windows-x64`, Vulkan 프리셋 `windows-x64-vulkan`)
  - base 다국어 GGML 모델 다운로드 및 로딩 루틴 구현
  - 청크 단위 스트리밍 추론 구조 설계 (이전 컨텍스트 유지, 문장 경계 처리)
  - 언어 자동 감지(auto-detect) 및 언어 강제 지정 옵션 제공
  - 벤치마크: CPU / Vulkan 구성별 RTF(Real-Time Factor) 측정, 한/일/영 인식 정확도 테스트
- **Step 4: llama.cpp 연동 (문맥 번역)**
  - llama.cpp 서브모듈 연동 및 번역용 경량 GGUF 모델 선정/양자화
  - 이전 대화 맥락 N턴을 포함한 System Prompt 설계
  - 인터넷 방송 신조어·은어 처리를 위한 프롬프트 가이드 및 사전(glossary) 구성
  - Token-by-Token 스트리밍 추론 구현 (KV 캐시 재사용으로 지연 시간 최소화)
  - STT → 번역 파이프라인 연결 및 번역 품질 회귀 테스트 케이스 작성
- **Step 5: 자막 오버레이 (브라우저 확장 프로그램)**
  - 방송을 브라우저로 보므로, 별도 창 대신 확장 프로그램이 영상 위에 자막을 그리는 방식으로 구현
  - 앱의 로컬 서버(페어링 키 인증)에서 자막을 받아 표시하고, 방송 정보와 채팅을 앱으로 전달
  - 말이 이어지면 앞의 자막과 합쳐 다시 번역하고 화면의 자막을 교체
  - E2E 통합 테스트: 캡처 → VAD → STT → LLM → 오버레이 전체 파이프라인 지연 시간(목표: 발화가 끝난 뒤 약 1.5초 이내) 측정
- **Step 6: 화자 분리 (Speaker Diarization)**
  - sherpa-onnx 연동 및 화자 임베딩 모델 선정
  - 화자 번호 매기기(클러스터링)와 pyannote 화자 분할은 여러 사람이 빠르게 주고받는 방송에서 화자 바뀜을 3~35%밖에 찾지 못해 보류
  - 대신 앞뒤 발화의 맞닿은 부분 목소리를 비교해, 다른 사람의 말은 앞 문장에 합치지 않음
  - 검증: 화자별 색이 들어간 유튜브 자막(클립 7개)을 정답으로 채점

## 4. 프로젝트 폴더 구조

플랫폼 독립 코어(`core/`)와 플랫폼별 쉘(`windows/`)을 분리한 Core-driven 구조로 구성합니다. 다른 플랫폼을 추가할 때는 `windows/`와 같은 층에 쉘 디렉토리만 더합니다.

```
.
├── core/                          # [C++] 플랫폼 독립적인 핵심 엔진
│   ├── audio/                     # 오디오 버퍼링 및 VAD 알고리즘 구현체
│   ├── inference/                 # whisper.cpp 및 llama.cpp 래핑 클래스, 번역 API 클라이언트
│   ├── net/                       # HTTPS 요청 인터페이스 (구현은 플랫폼별 쉘에 둠)
│   ├── server/                    # 브라우저 확장 프로그램과 통신하는 로컬 서버
│   ├── text/                      # 번역 결과 후처리 (가타카나 표기, 글자 종류 판별, 존댓말을 반말로)
│   └── models/                    # GGUF 양자화 모델 파일 보관 (gitignore)
├── windows/                       # [Windows] 데스크톱 쉘
│   ├── capture/                   # WASAPI 루프백 캡처 (miniaudio), 오디오 파일 입력
│   ├── net/                       # WinHTTP로 구현한 HTTPS 요청
│   └── main.cpp                   # 윈도우 실행 진입점
├── glossary/                      # 번역 용어집 (방송에서 자주 나오는 속어와 신조어)
├── extension/                     # [브라우저] 영상 위에 자막을 표시하는 확장 프로그램
│   ├── background.js              # 앱의 로컬 서버에서 자막을 받아 페이지로 전달
│   ├── content/                   # 자막 표시 (sites/ 아래에 사이트별 화면 구조 코드)
│   └── popup/                     # 페어링 코드 입력과 설정
├── installer/                     # [배포] Windows 설치 프로그램 (Inno Setup)과 실행 스크립트
└── third_party/                   # 서브모듈로 관리하는 외부 라이브러리 (miniaudio, whisper.cpp, llama.cpp)
```

## 5. 🧑‍💻 개발 컨벤션

### 네이밍 규칙

C++ 코드는 아래 네이밍 규칙을 따릅니다.

| 대상 | 규칙 | 예시 |
| --- | --- | --- |
| 클래스/구조체 (C++) | PascalCase | `AudioCapture`, `InferenceEngine` |
| 일반 함수 / 변수 (C++) | snake_case | `start_audio_stream()`, `buffer_size` |
| 상수 / 매크로 (C++) | UPPER_SNAKE_CASE | `MAX_TOKEN_LENGTH` |

## 6. Git 브랜치 및 커밋 전략

### 브랜치 전략 (Git Flow 기반)

- `main`: 안정적인 빌드가 가능한 릴리즈 브랜치
- `dev`: 메인 개발 통합 브랜치
- `<type>/<설명>`: 단위 작업 브랜치. `dev`에서 분기하고 `dev`로 PR을 보냅니다.
  - `<type>`은 아래 커밋 Type과 동일하게 사용합니다.
  - `<설명>`은 영문 소문자 kebab-case로 작성합니다. (예: `feat/wasapi-loopback`, `chore/cmake-x64-skeleton`)
  - 브랜치 하나는 PR 하나로 끝나는 작은 단위로 유지하고, merge 후 삭제합니다.

### 커밋 Type

| Type | 사용 상황 | 예시 |
| --- | --- | --- |
| feat | 새로운 기능 추가 | `feat: WASAPI 루프백 캡처 추가` |
| fix | 버그 수정 | `fix: whisper 컨텍스트 해제 누락으로 인한 메모리 누수 수정` |
| refactor | 기능 변화 없는 코드 개선 | `refactor: 링 버퍼 인덱스 계산 단순화` |
| perf | 성능 개선 (지연 시간, 메모리 등) | `perf: 번역 추론 시 KV 캐시 재사용` |
| test | 테스트 추가/수정 | `test: 링 버퍼 오버플로우 케이스 추가` |
| docs | 문서 수정 | `docs: 빌드 방법 갱신` |
| chore | 설정, 빌드, 패키지, 환경 작업 | `chore: whisper.cpp 서브모듈 추가` |

### 커밋 컨벤션

```
<type>: <제목>

- <무엇을 왜 바꿨는지>
- <무엇을 왜 바꿨는지>
```

- **제목**: 한국어, 50자 이내, 마침표 없이 "추가 / 수정 / 제거 / 개선" 같은 명사형으로 끝냅니다.
- **본문**: 선택 사항입니다. 제목만으로 부족할 때 둘째 줄을 비우고 `- ` 항목으로 작성합니다. (한 줄 72자 이내)
- 커밋 하나에는 하나의 논리적 변경만 담습니다.

커밋 메시지 템플릿은 [.gitmessage](.gitmessage)에 있습니다. 저장소를 clone한 뒤 한 번만 등록하면 `git commit` 실행 시 에디터에 자동으로 채워집니다.

```bash
$ git config commit.template .gitmessage
```

## 7. PR 및 코드 리뷰 규칙 (Pn 룰)

- **PR 조건**: 로컬 빌드 검증 완료 후 개설
- **PR 대상**: 작업 브랜치 → `dev` (`dev` → `main`은 릴리즈 시점에만). GitHub의 base 기본값은 `main`이므로 PR 생성 시 `dev`로 변경합니다.
- **PR 제목**: 커밋 제목과 같은 형식 (`<type>: <제목>`)
- **PR 본문**: [.github/PULL_REQUEST_TEMPLATE.md](.github/PULL_REQUEST_TEMPLATE.md) 양식을 사용합니다. GitHub에서 PR을 열면 자동으로 채워집니다.
  - `개요`: 무엇을 왜 했는지 1~3문장
  - `변경 사항`: 변경 내용을 항목별로 정리
  - `검증`: 실제로 확인한 항목만 체크하고, 해당 없는 항목은 삭제
  - `남은 이슈 (Pn)`: 이 PR에서 해결하지 않고 남긴 것을 아래 Pn 등급과 함께 기록
- **Merge 방식**: Create a merge commit. 작업 브랜치의 커밋을 그대로 남기고 merge 커밋 하나를 추가합니다.
- **충돌 해결**: `dev`를 작업 브랜치에 merge해 머지 커밋 하나로 해결합니다. (rebase / force push는 사용하지 않습니다.)
- **이슈**: GitHub 이슈는 사용하지 않습니다. 작업 단위는 로드맵과 PR로 추적합니다.
- **코드 리뷰 Pn 규칙** (1인 개발 환경이므로 스스로 체크리스트 목적으로 사용)
  - `P1`: 반드시 해결해야 하는 치명적 이슈 (메모리 릭, 크래시 등)
  - `P2`: 최적화 및 리팩토링 고려 대상 (Latency 개선 등)
  - `P3`: 나중에 처리해도 되는 UI 디테일

## 8. 빌드 및 실행 방식

### 설치 프로그램으로 설치 (Windows x64, ARM64)

1. [Releases](https://github.com/higashiaka/Overlay-Trans/releases)에서 `OverlayTrans-Setup-<버전>.exe`를 받아 실행합니다. 설치 프로그램이 PC의 프로세서와 그래픽 환경에 맞는 앱을 내려받아 사용자 폴더(`%LOCALAPPDATA%\Programs\OverlayTrans`)에 설치합니다. 관리자 권한은 필요하지 않습니다.
2. 설치가 끝나면 앱이 자동으로 시작되며 필요한 모델을 내려받습니다. 인터넷 연결이 필요하고, 중간에 끊겨도 바탕 화면의 OverLay-Trans를 다시 실행하면 이어서 받습니다.
3. 준비가 끝나면 창이 숨겨지고 알림 영역(시계 옆)에 아이콘이 생깁니다. 아이콘을 오른쪽 클릭해 "페어링 코드 복사"를 누른 뒤, 아래 [브라우저 확장 프로그램](#브라우저-확장-프로그램-트위치-유튜브)의 순서대로 확장 프로그램을 연결합니다. 확장 프로그램은 설치 폴더의 `extension` 폴더에 있습니다.
4. 아이콘 메뉴에서 로그 창을 보거나 앱을 종료할 수 있습니다.

설치 프로그램이 고르는 앱과 첫 실행 기본값은 PC 환경에 따라 다릅니다. 그래픽 메모리와 GPU 사용 가능 여부는 앱에서도 다시 확인하며, `options.txt`에 직접 적은 값이 우선합니다.

| 프로세서 | 받는 앱 | 음성 인식 | 번역 |
| --- | --- | --- | --- |
| x64, Vulkan GPU 6GB 이상 | Vulkan 빌드 | large-v3-turbo, GPU | Gemma 3 4B, GPU 일부 |
| x64, Vulkan GPU 2~6GB | Vulkan 빌드 | small, GPU | Gemma 3 4B, 여유 메모리에 따라 GPU 일부 또는 CPU |
| x64, Vulkan GPU 없음 | CPU 빌드 | base, CPU | Gemma 3 4B, CPU |
| ARM64 (스냅드래곤 X) | CPU 빌드 | small, CPU | Gemma 3 4B, CPU |

- Vulkan 패키지는 그래픽 드라이버와 그래픽 메모리가 확인될 때만 선택합니다. 앱에서 GPU를 사용할 수 없으면 CPU 설정으로 실행합니다.
- 스냅드래곤 X는 GPU를 쓰지 않습니다. Adreno GPU로는 CPU보다 느렸습니다. ([측정 결과](#측정-결과-snapdragon-x-x1-26-100-8코어--adreno-x1-45-전원-연결))
- 실행 옵션은 설치 폴더의 `options.txt`에 한 줄에 하나씩 적습니다. 기본 원본 언어는 자동 감지이며 확장 프로그램에서 바꿀 수 있습니다. 창을 숨기지 않으려면 `--background off`를 적습니다.
- 음성 인식 모델을 바꾸려면 `--stt-model models\ggml-base.bin`처럼 whisper.cpp 모델 이름을 적습니다. 없는 모델은 다음에 실행할 때 내려받습니다.
- 제거는 Windows 설정의 "설치된 앱"에서 합니다. 내려받은 모델도 함께 지워집니다.

### 소스에서 빌드

```bash
# 1. 저장소 및 서브모듈 클론
$ git clone --recursive https://github.com/higashiaka/Overlay-Trans.git
$ cd Overlay-Trans

# 2. VAD / STT / 번역 모델 다운로드 (core/models/는 git에 포함되지 않음. 번역 모델은 약 2.5GB)
$ curl -L -o core/models/ggml-silero-v6.2.0.bin https://huggingface.co/ggml-org/whisper-vad/resolve/main/ggml-silero-v6.2.0.bin
$ curl -L -o core/models/ggml-large-v3-turbo-q5_0.bin https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-large-v3-turbo-q5_0.bin
$ curl -L -o core/models/3dspeaker_speech_campplus_sv_zh_en_16k-common_advanced.onnx https://github.com/k2-fsa/sherpa-onnx/releases/download/speaker-recongition-models/3dspeaker_speech_campplus_sv_zh_en_16k-common_advanced.onnx
$ curl -L -o core/models/gemma-3-4b-it-Q4_K_M.gguf https://huggingface.co/ggml-org/gemma-3-4b-it-GGUF/resolve/main/gemma-3-4b-it-Q4_K_M.gguf

# 3. Windows x64 빌드 (Visual Studio 2022, CMake 3.21 이상)
$ cmake --preset windows-x64
$ cmake --build --preset windows-x64

# 4. 실행 (저장소 루트에서 실행)
$ ./build/windows-x64/windows/Release/OverlayTransWin.exe

# 언어를 지정하면 자동 감지보다 빠름. 모델 경로는 --stt-model, --llm-model, --vad-model로 바꿀 수 있음
$ ./build/windows-x64/windows/Release/OverlayTransWin.exe --language ja

# STT에 자주 나오는 이름과 용어를 미리 알려 주면 그 표기로 인식될 확률이 올라감
$ ./build/windows-x64/windows/Release/OverlayTransWin.exe --language ja --stt-hint "ビッツ、サブスク、ギフト"

# 번역 용어집: UTF-8 텍스트 파일에 한 줄에 하나씩 "원문 = 번역" 형식으로 적음 (예: 明後日 = 모레)
# glossary/ja-ko-stream.txt에 방송에서 자주 나오는 속어와 신조어(メロい, キモい, 草 등)를 모아 둠
$ ./build/windows-x64/windows/Release/OverlayTransWin.exe --language ja --glossary glossary/ja-ko-stream.txt

# DeepL 번역을 초안으로 받아, 그 초안을 참고해 로컬 번역 모델로 번역 (DEEPL_API_KEY 환경 변수 필요)
# DeepL은 낱말 뜻이 정확하지만 끊긴 말을 끊긴 대로 옮겨 읽기 어렵고, 로컬 모델은 문장을 자연스럽게 다듬지만 낱말을 틀리기 쉬움
# 초안을 받지 못하면 로컬 모델만으로 번역하고, 로컬 모델이 원문 일부를 빠뜨리면 초안을 씀. 문장마다 약 0.4초가 더 걸림
$ ./build/windows-x64/windows/Release/OverlayTransWin.exe --language ja --translator hybrid --glossary glossary/ja-ko-stream.txt

# 로컬 번역 모델 대신 DeepL로 번역 (인터넷 연결과 API 키 필요. DeepL API Free는 월 50만~100만 자 무료)
# API 키는 DEEPL_API_KEY 환경 변수로 넘김. 번역문의 존댓말 어미는 반말로 바꿈
# 로컬 번역 모델을 불러오지 않으므로 그만큼 VRAM이 남음. 용어집과 방송 정보는 쓰지 않음
$ ./build/windows-x64/windows/Release/OverlayTransWin.exe --language ja --translator deepl

# 오디오/영상 파일(MP4, M4A, MP3, WAV, FLAC 등)을 재생 없이 바로 처리. 같은 파일로 모델과 설정을 반복 비교할 때 사용
# 테스트용 파일은 sample/ 폴더에 두면 git에 포함되지 않음
$ ./build/windows-x64/windows/Release/OverlayTransWin.exe --language ja --input sample/recording.mp4

# 말이 잠깐 멈추면 발화가 끝났다고 확정되기 전에 인식을 미리 시작해 자막을 앞당김 (기본으로 켜짐). 끄려면 off
$ ./build/windows-x64/windows/Release/OverlayTransWin.exe --language ja --early-stt off

# 끊어서 내보낸 말이 1.4초 안에 이어지면, 앞의 말과 합쳐 다시 번역해 화면의 자막을 바꿈 (기본으로 켜짐). 끄려면 off
# 자막이 너무 길어지지 않도록 네 구간, 일본어 약 35자까지만 합침. 로그의 "gap"은 앞 구간과의 사이에 빈 시간
$ ./build/windows-x64/windows/Release/OverlayTransWin.exe --language ja --merge-sentences off

# 번역문이 다 만들어지기 전에, 만들어진 부분부터 자막으로 보냄 (기본으로 켜짐). 끄려면 off
$ ./build/windows-x64/windows/Release/OverlayTransWin.exe --language ja --stream-subtitles off

# STT가 한 번에 계산하는 길이 (한 칸에 20ms). 기본은 768칸으로, 모델 전체(1500칸=30초)를 계산할 때보다
# 인식 시간이 1/3 정도로 줄지만 인식 결과가 일부 달라짐. 발화가 더 길면 그 발화만 자동으로 늘림. 0이면 모델 전체를 계산
$ ./build/windows-x64/windows/Release/OverlayTransWin.exe --language ja --stt-audio-ctx 0

# 쉼 없이 이어지는 발화를 최대 3초마다 STT로 넘겨 자막을 앞당기는 실험 (기본은 6000ms, 범위 1000~30000ms)
# 최근의 약한 말소리 경계에서 자르므로 단어 중간이 잘릴 수 있음. 짧을수록 인식 호출과 문맥 손실이 늘어남
# 32ms VAD 창과 시작 여유 오디오가 추가될 수 있으며, 실제 자막 지연에는 STT와 번역 시간이 더해짐
$ ./build/windows-x64/windows/Release/OverlayTransWin.exe --language ja --stt-max-buffer-ms 3000

# AlignAtt 실험: 발화 중 1초마다 인식하고, 실제 cross-attention이 끝 400ms를 참조하는 토큰부터 보류
# 다음 오디오에서는 이미 확정한 토큰을 고정하고 이어서 인식. 기본 off; 전체 가설+attention 재계산 비용이 추가됨
$ ./build/windows-x64/windows/Release/OverlayTransWin.exe --language ja --stt-alignatt on
# 구현 범위와 검증 방법: docs/stt-streaming.md

# 시작한 뒤 콘솔 창을 숨기고 알림 영역 아이콘으로만 둠 (설치본은 기본으로 켜짐). 아이콘 메뉴로 다시 볼 수 있음
$ ./build/windows-x64/windows/Release/OverlayTransWin.exe --language ja --background on

# 이어진 말을 합칠 때 앞뒤 목소리를 비교해, 다른 사람(게임 음성, 함께 방송하는 사람)의 말은 합치지 않음 (기본으로 꺼짐)
# 혼자 하는 방송에서는 같은 사람의 말도 다른 사람으로 잘못 보는 일이 많아 끔. 여러 사람이 하는 방송에서 on으로 켬
# 로그에 "voice 유사도"와 합치지 않은 경우 "other voice"가 표시됨
$ ./build/windows-x64/windows/Release/OverlayTransWin.exe --language ja --voice-match on

# (디버깅) 캡처한 오디오를 WAV 파일로 저장
$ ./build/windows-x64/windows/Release/OverlayTransWin.exe --dump-wav capture.wav
```

### 브라우저 확장 프로그램 (트위치, 유튜브)

`extension/` 폴더의 확장 프로그램이 앱에서 자막을 받아 트위치와 유튜브 영상 위에 표시합니다. 크롬 기반 브라우저(크롬, 웨일, 엣지)에서 동작합니다.

1. 브라우저 주소창에 `chrome://extensions`(웨일은 `whale://extensions`)를 입력해 엽니다.
2. "개발자 모드"를 켜고 "압축해제된 확장 프로그램을 로드합니다"를 눌러 `extension` 폴더를 선택합니다.
3. 앱을 실행하고, 콘솔에 출력된 `Pairing code: ...` 값을 복사합니다. (알림 영역 아이콘 메뉴의 "페어링 코드 복사"로도 복사할 수 있습니다.)
4. 브라우저의 확장 프로그램 아이콘을 눌러 페어링 코드를 입력하고 "연결"을 누릅니다. (한 번만 하면 됩니다.)
5. 팝업의 **번역 설정**에서 원본 음성 언어와 번역 언어, 번역 조합을 고릅니다. **DeepL 단독 / 로컬 LLM / 원격 LLM 단독 / DeepL 초안 + 원격 LLM**을 지원합니다. 원격 LLM을 쓰는 조합에서는 **LLM 서비스**를 추가로 선택합니다. DeepL이 포함된 조합에는 자신의 DeepL API 키가 필요합니다.
6. 설정을 저장하면 실행 중인 Windows 앱에 바로 전달됩니다. 새 언어와 번역 방식은 다음 발화부터 적용됩니다.
7. 트위치나 유튜브에서 방송을 열면 영상 아래쪽에 자막이 표시됩니다. 이미 열려 있던 탭은 새로 고칩니다.

DeepL API 키는 확장 프로그램 저장소에 보관하지 않습니다. 앱이 Windows 사용자 계정에 연결된 방식으로 보호해 `%LOCALAPPDATA%\OverlayTrans\translation-settings.json`에 저장합니다. 팝업에서 키를 비워 두고 다시 저장하면 기존 키가 유지됩니다. 번역 언어는 한국어, 영어, 일본어를 지원하고 원본 음성은 자동 감지 또는 일본어, 영어, 한국어로 지정할 수 있습니다.

#### GPT·Claude 계정으로 번역하기

1. 번역 방식에서 **원격 LLM 단독** 또는 **DeepL 초안 + 원격 LLM**을 고르고, LLM 서비스에서 **ChatGPT (Codex)** 또는 **Claude Code**를 선택합니다.
2. ChatGPT는 **Continue with ChatGPT**를 누르고 브라우저에서 본인 구독 사용 권한을 허용합니다. Windows 연결 창에서 전송 항목을 확인한 뒤 `YES`를 입력해 자동 번역을 켭니다. Claude는 **설치·로그인**을 누릅니다. 팝업이 닫히는 것이 불편하면 **설정 창에서 계속하기**를 누르세요.
3. 브라우저에서 로그인을 마친 뒤 **연결 확인**을 누르고 연결된 계정이 표시되면 **설정 저장**을 누릅니다. 다음 발화부터 적용됩니다.

앱에 비밀번호나 로그인 토큰을 입력할 필요가 없습니다. ChatGPT 연결 정보는 Windows 사용자 계정으로 암호화해 로컬에 보관합니다. **ChatGPT 연결 관리**에서 연결을 다시 설정하거나 해제할 수 있습니다. Claude 인증은 공식 CLI가 관리합니다. Codex 설치에는 Node.js LTS가 필요하고, 없으면 WinGet으로 설치를 진행합니다. WinGet이 없는 PC에서는 [Node.js LTS](https://nodejs.org)를 먼저 설치하세요. Claude Code는 공식 Windows 설치 프로그램을 사용합니다. 수동 설치·로그인은 [Codex CLI](https://github.com/openai/codex)와 [Claude Code](https://code.claude.com/docs/en/setup)의 안내를 따를 수도 있습니다.

모델 입력란은 비워 두면 CLI 기본 모델을 사용합니다. 특정 모델을 쓰려면 해당 계정에서 지원하는 모델 이름을 입력하세요. GPT와 Claude의 모델 설정은 각각 보관됩니다. 실행 옵션으로는 `--translator codex`, `--translator claude`, `--codex-model <모델>`, `--claude-model <모델>`을 사용할 수 있습니다. 저장된 번역 설정이 있으면 실행 옵션보다 우선합니다.

**DeepL 초안 + 원격 LLM**은 DeepL 초안을 먼저 자막으로 표시하고, 선택한 서비스가 원문·초안을 참고해 다듬은 결과가 완성되면 교체합니다. 보정 중에는 초안을 유지합니다. 원격 호출이 실패하면 DeepL 초안을 유지하고, DeepL 초안이 실패하면 원격 LLM이 원문을 직접 번역합니다. 기기 내 번역 모델은 필요하지 않습니다. 실행 옵션은 `--translator remote-hybrid --llm-service codex --codex-model <모델>`입니다. 원격 단독은 `--translator remote`를 사용합니다. 기존 `codex`, `claude`, `codex-hybrid`, 로컬 하이브리드·비교 설정도 계속 읽을 수 있습니다.

#### OmniRoute로 번역하기

원격 LLM 조합에서 **LLM 서비스 → OmniRoute**를 선택하고 API 주소(기본 `http://localhost:20128/v1`), OmniRoute에서 설정한 모델 ID 또는 콤보 이름, 필요한 경우 API 키를 입력합니다. [OmniRoute](https://github.com/cheaper-inference/OmniRoute)의 OpenAI 호환 `/chat/completions` API로 번역을 요청합니다. HTTP와 HTTPS 주소를 지원합니다. 번역 원문·최근 번역·방송 정보·채팅·용어집과, 하이브리드에서는 DeepL 초안을 함께 전달합니다. 현재 응답은 완성된 번역 단위로 표시합니다.

OmniRoute API 키도 DeepL 키와 같이 Windows 사용자 계정으로 암호화해 저장하며, 설정 조회 시 키 원문은 반환하지 않습니다. 키 입력을 비우면 기존 키를 유지합니다. 실행 옵션으로 `--translator remote --llm-service omniroute --omniroute-url http://localhost:20128/v1 --omniroute-model <모델>`을 사용할 수 있고, 키는 `OMNIROUTE_API_KEY` 환경 변수로도 지정할 수 있습니다. 저장된 설정이 있으면 실행 옵션보다 우선합니다.

ChatGPT 번역은 연결한 구독이 허용하는 사용량을 소비하며 OpenAI API 키 입력이나 별도 API 결제가 필요하지 않습니다. 공유 사용량 한도와 계정의 ChatGPT 크레딧 설정이 적용됩니다. 음성 인식 원문, 최근 번역, 설정한 용어집·방송 정보·채팅 맥락이 선택한 서비스로 전송됩니다. ChatGPT는 Codex App Server 프로세스를 재사용하면서 번역 요청마다 새 대화를 열고, 생성되는 번역부터 자막으로 표시합니다. 직전 자막은 최대 3개, JSON 기준 1,800바이트까지 참고하며 방송 맥락이 바뀌면 이전 자막 기록을 비웁니다. Claude는 요청마다 CLI를 실행합니다. 호출은 45초 후 중단되며, 사용 한도, 로그인 만료, 잘못된 모델, 시간 초과로 번역이 실패하면 기존 동작대로 원문을 표시합니다. 번역 중에는 파일·명령 실행 도구와 MCP를 끄고 별도 임시 폴더에서 실행합니다.

**실시간 비교**는 한 번 인식한 발화를 DeepL과 하이브리드에 함께 사용해 영상 위에 두 결과를 표시합니다. 하이브리드가 쓰는 DeepL 초안을 비교에도 재사용하므로 발화당 DeepL 요청은 한 번입니다. 기기 내 번역 모델을 불러오는 동안에는 저장에 시간이 걸릴 수 있습니다.

실시간 입력에서는 번역을 별도 스레드에서 처리하므로 CLI 응답을 기다리는 동안에도 음성 인식은 계속됩니다. 앞 번역을 기다리며 쌓인 CLI 발화는 최대 3개·1,200바이트까지 순서대로 묶어 처리합니다. 발화를 모으려고 추가로 기다리거나 내용을 버리지는 않습니다. 화자 비교를 켜면 개별 음성 구간을 유지하기 위해 묶지 않습니다. 긴 자막이 한 번에 표시될 수 있으며, CLI 응답 자체에 걸리는 시간은 여전히 남습니다.

사이트 화면 구조에 의존하는 코드는 `extension/content/sites/`에 사이트별 파일로 분리되어 있습니다.

앱은 실행되면 이 PC 안에서만 접속할 수 있는 로컬 서버(`127.0.0.1:47815`)를 열고, 시작할 때 페어링 코드를 출력합니다.

- 페어링 코드는 `포트-키` 형식이며, 키는 `%LOCALAPPDATA%\OverlayTrans\pairing-token.txt`에 저장되어 다음 실행에도 그대로 쓰입니다.
- 키가 맞지 않는 요청과 일반 웹페이지에서 온 요청은 거부합니다.
- 포트는 `--port <번호>`로 바꿀 수 있습니다. 포트가 이미 쓰이고 있으면 앱이 시작되지 않습니다.

| 요청 | 설명 |
| --- | --- |
| `GET /v1/ping` | 연결과 페어링 키 확인 |
| `GET /v1/settings` | 현재 번역 설정 조회 (API 키 원문 제외) |
| `POST /v1/settings` | 번역 설정 저장 및 실행 중인 앱에 적용 |
| `GET /v1/subtitles?after=<번호>` | 해당 번호 이후의 자막(원문, 번역). 없으면 새 자막이 나올 때까지 최대 20초 기다림. 자막의 `replaces`가 0이 아니면 화면에 있는 그 번호의 자막을 이 자막으로 바꿈 |
| `POST /v1/context` | 방송 정보 전달 (JSON: `channel`, `title`, `category`). 번역 지시문에 쓰임 |
| `POST /v1/chat` | 새로 올라온 채팅 전달 (JSON: `messages[{name, text}]`). 앱을 `--chat-context on`으로 실행한 경우에만 직후 발화의 번역 맥락으로 쓰임 (기본은 꺼짐) |

모든 요청에 `Authorization: Bearer <키>` 헤더가 필요합니다.

### GPU(Vulkan) 가속 빌드

[Vulkan SDK](https://vulkan.lunarg.com/sdk/home) 설치가 필요합니다. (`winget install KhronosGroup.VulkanSDK`)

```bash
$ cmake --preset windows-x64-vulkan
$ cmake --build --preset windows-x64-vulkan

# 기본으로 GPU 0번을 사용. --gpu-device <번호>로 장치를 바꾸고, --device cpu로 CPU를 강제할 수 있음
$ ./build/vk/windows/Release/OverlayTransWin.exe --language ja
```

- Vulkan 빌드는 폴더가 깊어 Windows 경로 길이 제한(260자)에 걸릴 수 있습니다. 저장소를 짧은 경로에 clone하세요. 빌드 폴더 이름이 `build/vk`로 짧은 것도 이 때문입니다.

#### VRAM이 모자랄 때

STT 모델과 번역 모델의 합이 남은 VRAM을 넘으면, 넘친 부분이 일반 메모리로 밀려나 추론이 몇 배 느려집니다. 다른 프로그램(브라우저 등)이 쓰는 VRAM도 함께 계산해야 합니다. 이때는 번역 모델을 GPU에 일부만 올리는 편이 빠릅니다.

```bash
# 번역 모델의 층 중 16개만 GPU에 올림 (-1이면 전부, 0이면 CPU만)
$ ./build/vk/windows/Release/OverlayTransWin.exe --language ja --llm-gpu-layers 16
```

#### 측정 결과 (Ryzen 9 9900X / Radeon RX 6600 8GB, 실제 방송 음성)

발화 구간 하나당 STT 처리 시간 (Vulkan, 언어 지정 시):

| STT 모델 | 처리 시간 | VRAM |
| --- | --- | --- |
| base | 약 0.08초 | 약 0.3GB |
| small | 약 0.22초 | - |
| large-v3-turbo-q5_0 | 약 0.81초 | 약 2.0GB |

STT를 large-v3-turbo로 두고, 다른 프로그램이 VRAM을 약 3.5GB 쓰는 상태에서 잰 번역 시간:

| 번역 모델 | GPU에 올린 층 | 번역 평균 |
| --- | --- | --- |
| Gemma 3 4B | 전부 (VRAM 초과) | 약 0.81초 |
| Gemma 3 4B | 16 | 약 0.51초 |
| Qwen 3.5 4B | 12 | 약 0.74초 |
| Qwen 3.5 2B | 전부 | 약 0.13초 |

### Windows ARM64 빌드 (스냅드래곤 X)

스냅드래곤 X PC에서 직접 빌드합니다. Visual Studio 2022(또는 Build Tools)의 ARM64 C++ 도구, Clang, Python이 필요합니다. (`winget install LLVM.LLVM`) Visual Studio의 컴파일러(cl)로는 빌드되지 않습니다.

`cmake`, `ninja`, `clang`을 PATH에서 찾을 수 있어야 합니다. CMake와 Ninja는 Visual Studio에 들어 있는 것을 써도 됩니다.

```bash
# CPU만 사용
$ cmake --preset windows-arm64
$ cmake --build --preset windows-arm64

# 번역을 Adreno GPU(OpenCL)로 처리. OpenCL 헤더와 로더는 빌드할 때 내려받음
$ cmake --preset windows-arm64-opencl
$ cmake --build --preset windows-arm64-opencl

$ ./build/cl/windows/OverlayTransWin.exe --language ja
```

- OpenCL 빌드에서도 음성 인식은 CPU로 처리합니다. whisper.cpp가 OpenCL 백엔드에 모델을 올리지 못하기 때문입니다.
- 스냅드래곤 X(ARMv8.7) 전용으로 빌드되므로 그보다 오래된 ARM 프로세서에서는 실행되지 않습니다.
- 기본 STT 모델(large-v3-turbo)은 CPU에서 발화 하나에 9초 가까이 걸려 쓸 수 없습니다. `--stt-model`로 small을 지정하세요.

```bash
$ curl -L -o core/models/ggml-small.bin https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-small.bin
$ ./build/arm64/windows/OverlayTransWin.exe --language ja --stt-model core/models/ggml-small.bin --stt-audio-ctx 384
```

- `--stt-audio-ctx 384`를 함께 쓰면 인식 시간이 절반으로 줄어듭니다. 대신 짧은 감탄사나 말이 아닌 소리를 놓치는 일이 조금 늘어납니다.
- 스레드는 코어의 절반(8코어면 4개)만 씁니다. 파일을 처리할 때는 6개가 15%쯤 빠르지만, 방송을 보는 중에는 5개 이상에서 인식이 4~10초씩 멈추는 일이 30초에 한 번꼴로 생겼습니다.
- 번역 모델을 ARM에 맞게 다시 배열한 사본(`GGML_CPU_REPACK`)은 만들지 않습니다. 만들면 번역이 20~25% 빨라지지만 메모리를 2.4GB 더 써서(앱 전체 4.6GB), 16GB PC에서 브라우저와 함께 돌리면 메모리가 바닥나 몇 초씩 멈춥니다.

#### 방송을 보면서 잰 결과 (Snapdragon X X1-26-100 8코어, STT small, `--stt-audio-ctx 384`, 번역 Gemma 3 4B)

트위치 잡담 방송을 2분 30초씩 세 번 본 결과입니다. (발화 117개)

| 항목 | 중앙값 | 최대 |
| --- | --- | --- |
| 음성 인식 | 0.8~1.0초 | 2.3초 |
| 번역 | 1.6~1.9초 | 5.6초 |
| 말이 끝난 뒤 첫 자막까지 | 2.7~3.9초 | - |
| 말이 끝난 뒤 번역 완성까지 | 3.3~4.7초 | - |

앱은 메모리를 약 2.2GB 씁니다.

#### 파일로 잰 결과 (Snapdragon X X1-26-100 8코어 / Adreno X1-45, 전원 연결)

일본어 문장 8개를 이은 98초 분량의 파일을 처리한 결과입니다. 번역 시간은 앞 문장에 합치지 않은 새 문장 기준입니다. 스레드 6개, 번역 모델 사본을 만드는 설정으로 잰 값이라 지금의 기본 설정보다 조금 빠르게 나와 있습니다.

발화 구간 하나당 STT 처리 시간 (CPU):

| STT 모델 | 처리 시간 | 인식 품질 |
| --- | --- | --- |
| base | 약 0.4초 | 낱말을 자주 틀림 (凍結 → 統結, H2A → A12a) |
| small | 약 1.4초 | 대체로 맞음 |
| large-v3-turbo-q5_0 | 약 8.7초 | - |

번역 시간:

| 번역 모델 | 장치 | 번역 평균 | 번역 품질 |
| --- | --- | --- | --- |
| Gemma 3 4B | CPU | 약 1.4초 | 자연스러움 |
| Gemma 3 4B | Adreno GPU | 약 2.5초 | 위와 같음 |
| Qwen 3.5 2B | CPU | 약 0.8초 | 뜻이 자주 틀리고 따옴표와 "라고 말합니다"를 덧붙임 |
| Qwen 3.5 2B | Adreno GPU | 약 1.1초 | 위와 같음 |

- 이 GPU에서는 번역을 GPU에 올려도 CPU보다 느리고, 음성 인식도 0.4초에서 1.1초로 느려집니다. CPU 빌드(`windows-arm64`)에 STT small, 번역 Gemma 3 4B 조합을 권합니다.
### 릴리즈 만들기

`.github/workflows/release.yml`이 패키지와 설치 프로그램을 만듭니다. 패키지는 환경별 앱을 묶은 zip이고(`x64-vulkan`, `x64-cpu`, `arm64-cpu`), 설치 프로그램은 그중 PC에 맞는 것을 릴리즈에서 내려받아 설치합니다.

1. `CMakeLists.txt`의 `project(... VERSION x.y.z)`를 올리고 `dev`를 `main`에 merge합니다.
2. `main`에 `v<버전>` 태그를 올립니다. (`git tag v1.0.0` → `git push origin v1.0.0`) 태그와 프로젝트 버전이 다르면 빌드가 실패합니다.
3. Actions가 패키지 zip 세 개와 설치 프로그램을 릴리즈 초안에 올립니다. 내용을 확인한 뒤 GitHub에서 공개합니다. 공개하기 전에는 설치 프로그램이 패키지를 내려받지 못합니다.

- 설치 프로그램에는 패키지의 SHA-256이 들어 있어, 릴리즈의 zip을 나중에 바꿔 올리면 설치가 거부됩니다. zip을 고치려면 설치 프로그램도 다시 만들어야 합니다.
- 설치 프로그램이 고르는 규칙은 `installer/OverlayTrans.iss`의 `SelectPackage`에 있습니다.

태그 없이 Actions 탭에서 Release 워크플로를 직접 실행하면, 만들기만 해서 실행 결과(Artifacts)에 올립니다.

로컬에서 만들 때는 빌드한 뒤 아래를 실행합니다. ([Inno Setup 6](https://jrsoftware.org/isinfo.php) 필요)

```bash
# 패키지: build/installer/OverlayTrans-<버전>-<아키텍처>-<백엔드>.zip
$ powershell -ExecutionPolicy Bypass -File installer/package.ps1
$ powershell -ExecutionPolicy Bypass -File installer/package.ps1 -BuildDir build/windows-x64 -Arch x64 -Backend cpu
$ powershell -ExecutionPolicy Bypass -File installer/package.ps1 -BuildDir build/arm64 -Arch arm64 -Backend cpu

# 설치 프로그램: build/installer/OverlayTrans-Setup-<버전>.exe (위에서 만든 패키지만 지원)
$ powershell -ExecutionPolicy Bypass -File installer/make-installer.ps1

# 릴리즈에 올리기 전에 시험할 때는 내려받는 대신 로컬 패키지를 지정
$ build/installer/OverlayTrans-Setup-1.3.1.exe /PACKAGE=C:\path\OverlayTrans-1.3.1-arm64-cpu.zip
```

## 9. 추후 지원 예정 (현재 범위 제외)

현재는 Windows x64만 대상으로 개발합니다. 아래 항목은 x64 파이프라인을 완성한 뒤 검토합니다. `core/`를 플랫폼 독립으로 유지해, 프리셋·가속 백엔드·플랫폼 쉘만 추가하면 붙일 수 있도록 합니다.

### Windows ARM64 (스냅드래곤X)

- ARM64(MSVC 또는 Clang) CMake 프리셋 추가
- Adreno GPU에서 Vulkan 백엔드 동작 확인 (x64와 동일 코드 경로)
- Qualcomm QNN(Hexagon NPU) 백엔드 빌드 옵션 스파이크(PoC) — ggml QNN 백엔드 성숙도 및 지원 연산자 범위 확인
- 라데온 Vulkan vs 스냅드래곤X Vulkan/QNN 성능·배터리 소모 비교

### Android 포팅

#### 기술 스택

| 분류 | 기술 스택 | 상세 환경 / 주요 라이브러리 |
| --- | --- | --- |
| App Language | Kotlin | v2.0.x 기반 |
| GPU/NPU 가속 | Vulkan / Qualcomm QNN / Android NNAPI | 기본 백엔드는 Vulkan(Windows와 동일 코드 경로), 퀄컴 칩셋은 Hexagon NPU(QNN) 추가 가속, 비퀄컴 기기는 NNAPI로 폴백 |
| Audio Capture | AudioPlaybackCapture | 안드로이드 시스템 사운드 캡처 |
| UI Framework | WindowManager / Jetpack Compose | System Alert Window 기반 자막 오버레이 |
| Build System | Gradle + NDK (CMake) | 안드로이드 NDK 빌드 |

#### 개발 순서

- **Step 1: NDK 기반 JNI 브릿지 설계**
  - Phase 1에서 완성된 C++ 코어(whisper, llama, VAD)를 안드로이드 `src/main/cpp`로 이식
  - Android용 `CMakeLists.txt` 분리 및 `ANDROID` 매크로 기반 플랫폼 분기 처리
  - Kotlin ↔ C++ 함수 매핑을 위한 JNI 인터페이스 설계 (`JNIEXPORT`/`JNICALL` 함수 정의)
  - Native 라이브러리 로드 순서 및 초기화 흐름 정의, JNI 크래시 방지용 예외 처리/Logcat 연동
- **Step 2: 모바일 오디오 캡처 연동**
  - Foreground Service 기반 MediaProjection 권한 요청 플로우 구현
  - `AudioPlaybackCaptureConfiguration` 설정 (Android 10+) 및 `AudioRecord` 캡처 스트림 구성
  - 캡처한 PCM 데이터를 JNI를 통해 C++ Ring Buffer로 전달
  - 백그라운드 서비스 안정성 확보 (배터리 최적화 예외 처리, 서비스 재시작 로직)
- **Step 3: 모바일 최적화 및 하드웨어 가속**
  - whisper.cpp/llama.cpp에 Vulkan 백엔드 연동 (Windows와 동일 코드 경로 재사용)
  - 퀄컴 스냅드래곤 탑재 기기는 QNN(Hexagon NPU) 가속 경로 추가 적용, 비퀄컴 기기는 NNAPI/GPU delegate로 폴백
  - 4비트 양자화(Q4_K_M 등) 모델 적용 및 정확도/속도 트레이드오프 검증
  - Android Profiler를 통한 발열·배터리·메모리 사용량 프로파일링
  - Doze 모드 및 백그라운드 프로세스 우선순위 대응
- **Step 4: 안드로이드 오버레이 UI 구현**
  - `SYSTEM_ALERT_WINDOW` 권한 요청 및 `TYPE_APPLICATION_OVERLAY` 윈도우 생성
  - Jetpack Compose 기반 자막 뷰 구현 및 `WindowManager` 연동
  - 터치 패스스루 처리(제스처 충돌 방지) 및 화면 회전 대응
  - 최종 E2E 테스트: 실제 스트리밍 앱(YouTube/Twitch) 위에서 자막 표시 및 전체 파이프라인 검증

#### 폴더 구조

```
android/                           # [Android] 모바일 포팅 앱
├── app/src/main/cpp/              # core/ 디렉토리 심볼릭 링크 및 JNI 인터페이스
├── app/src/main/java/             # Kotlin 기반 안드로이드 UI 및 서비스
│   ├── service/                   # Foreground Service (화면 캡처 및 백그라운드 유지)
│   └── ui/                        # Jetpack Compose 기반 설정 및 권한 허용 화면
└── build.gradle.kts               # NDK CMake 연동 설정
```

#### 화면 목록

| 화면 이름 | 스크린 ID | 진입 경로 |
| --- | --- | --- |
| 권한 설정 및 대시보드 | MainScreen | 앱 최초 진입 시 |
| 백그라운드 제어 센터 | ControlService | 메인 화면에서 서비스 시작 선택 시 |
| 투명 자막 오버레이 | OverlayWindow | 서비스 구동 후 스트리밍 앱 진입 시 |
| 모델 다운로드 및 설정 | ModelConfigScreen | 메인 화면 우측 상단 톱니바퀴 선택 |

#### 네비게이션 플로우

```
[앱 최초 진입]
       │
       ▼
[MainScreen (권한 체크 및 STT/LLM 모델 검증)]
       │
       ├─► (모델 미설치 시) ─► [ModelConfigScreen] (GGUF 다운로드 관리)
       │
       ▼ (서비스 시작)
[Foreground Service 백그라운드 전환] ──┐
                                       │
       ┌───────────────────────────────┘
       ▼
[스트리밍 앱 (YouTube/Twitch) 실행]
       │
       ▼ (오디오 캡처 & JNI 추론 파이프라인 가동)
[OverlayWindow (화면 최상단 실시간 번역 자막 렌더링)]
```

#### 빌드

```bash
# 안드로이드 스튜디오에서 /android 폴더를 Open 한 후 Gradle Sync 진행
# local.properties 내 NDK 경로 설정 확인 후 빌드
```
