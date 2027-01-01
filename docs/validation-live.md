# 실시간 번역 검증 기록

[실시간 처리 구조](phase1.md) 구현 이후의 개발 단계를 기록한다. 각 수치는 해당 단계를 검증한 시점의 결과이며 최신 상태는 [성능 보고서](live-performance.md)와 [출시 기준](release-2.0.0.md)에 있다. 최종 Windows x64 Release 빌드는 out/live에 구성했다. 기존 out/rewrite, out/gpu-api의 upstream 소스 캐시를 사용했다. legacy 의존성과 배포 설정은 사용하지 않았다. 사용 방법은 [실시간 안내](live.md)를 참고한다.

## Phase 2 · 음성 처리

whisper.cpp에서 선택적 Silero CPU 검사를 추가하고 RMS, 발화 길이, 스레드 설정을 외부화했다. 장치 63을 지정한 테스트에서 CPU 전환 메시지와 일본어 인식 성공을 확인했다. Silero는 RMS로 얻은 후보 전체를 보거나 제외한다. 무음 분할 자체를 Silero로 대체하거나 긴 구간 경계를 겹쳐 재인식하지는 않는다.

아래 표는 일본어 6초 PCM16 음성 1개를 대상으로 모델을 한 번 로드한 뒤 첫 실행을 제외한 3회 평균이다. DXGI 수치는 실행 직후 프로세스의 로컬 비디오 메모리 사용량이다. 최대치 또는 GPU 전체 사용량과는 다르다.

| 모델 | RX 6600 평균 | RTF | DXGI 로컬 |
|---|---:|---:|---:|
| Base | 124.7ms | 0.021 | 321 MiB |
| Base + Silero | 133.9ms | 0.022 | 321 MiB |
| Small | 366.7ms | 0.061 | 712 MiB |
| Kotoba v2 Q5_0 | 1397.2ms | 0.233 | 758 MiB |
| Large V3 Turbo Q5_0 | 1412.4ms | 0.235 | 813 MiB |

CPU Base에서 2, 4, 6, 8, 12스레드의 평균은 각각 1364, 735, 571, 471, 407ms였다. 번역과 동시 실행 시 CPU 점유율까지 비교하지 않아 기본값 4를 유지한다. 이 녹음에는 정답 원문이 없어 인식 정확도는 별도 공개 낭독 자료로 평가했다.

```powershell
$env:OVERLAYTRANS_WHISPER_GPU = '0'
./out/live/speech_benchmark.exe core/models/ggml-base.bin build/issue77-ninja/japanese-speech.wav
python tests/speech/Cer.py out/live/overlaytrans.exe references.tsv core/models/ggml-base.bin core/models/ggml-small.bin
```

CER 입력은 헤더가 없는 UTF-8 TSV로 각 줄에 WAV 경로와 일본어 정답을 탭으로 구분한다. 파일 위치 기준 상대 경로를 허용한다. NFKC 정규화 후 문장부호와 공백을 제외하고 편집 거리를 전체 정답 문자 수로 나눈다.

### 일본어 문자 오류율

[Google FLEURS](https://huggingface.co/datasets/google/fleurs) ja_jp validation에서 30초 이내의 서로 다른 문장 ID를 순서대로 12개 선택했다. 데이터셋의 transcription 필드에 앞의 정규화 규칙을 적용했다. 합계 615문자다. 원본 발화나 전사는 패키지에 포함하지 않는다.

| 모델 | 편집 거리 합계 | CER |
|---|---:|---:|
| Whisper Base | 134 | 21.79% |
| Whisper Small | 66 | 10.73% |
| Kotoba Whisper v2 Q5_0 | 56 | 9.11% |
| Large V3 Turbo Q5_0 | 21 | 3.41% |

사용 ID는 1519, 1608, 1607, 1634, 1625, 1572, 1604, 1575, 1628, 1598, 1596, 1589다. 이 비교는 낭독 음성 소표본에 한정된다. 모델별 시간 표는 별도 6초 녹음으로 측정했다. 방송 음성 정확도나 채팅 보정 효과는 포함하지 않는다.

```powershell
$env:OVERLAYTRANS_WHISPER_GPU = '0'
python tests/speech/Fleurs.py out/live/overlaytrans.exe core/models/ggml-base.bin core/models/ggml-small.bin core/models/ggml-kotoba-whisper-v2.0-q5_0.bin core/models/ggml-large-v3-turbo-q5_0.bin
```

Python 3와 FFmpeg가 필요하다. FFmpeg가 PATH에 없으면 --ffmpeg로 실행 경로를 전달한다. 메타데이터와 평가용 WAV는 공개 데이터셋 서버에서 내려받으며 임시 PCM16 변환본은 시험 후 정리된다.

## Phase 3~4 · 번역과 문맥

기존 WinHTTP를 전용 번역 스레드에서 사용하며 제공자별 연결 핸들을 유지한다. 503은 200ms 후 한 번 재시도하며 429, 456과 반복 503은 휴지기를 적용한다. 시작한 동기 요청은 취소 시 응답을 무시한다. 서버 종료 시의 완전한 네트워크 취소와 병렬 LLM 수행은 미구현이다.

DeepL 초안, [OpenAI 구조화 출력](https://developers.openai.com/api/docs/guides/structured-outputs), 문맥·용어 사전 및 응답 검사를 연결했다. 테스트는 모의 제공자로 정상, 잘못된 ID, 거절·실패, 이전 기록, 필터링, 표시 모드 및 원문 전환을 검증했다. 당시에는 키가 없어 실제 요청을 확인하지 못했다. 이후 2026-12-31 방송 세션에서 DeepL 초안 277건을 받았고 발화 종료부터 초안 전달까지 최근 256건 평균은 1343ms, P95는 1401ms였다. 같은 세션의 LLM 보정 272건은 모두 실패해 초안을 유지했다. 사용 한도 초과로 추정하며 재확인이 필요하다. 번역 품질은 아래에 따로 평가했고 청구액은 확인하지 않았다.

```powershell
./out/live/translation_compare.exe tests/translation/Comparison.jsonl
```

각 줄에 ja, end_ms, chat 배열을 제공한다. 기본 실행은 외부 전송 없이 입력 구성을 출력한다. 명시적으로 --paid를 붙이면 한 줄당 DeepL 초안 한 건을 공유하고 LLM 네 건을 요청한다. 뒤에 서비스 이름을 붙이면 해당 LLM을 쓰고 생략하면 OpenAI API를 쓴다. LLM 실패는 원인을 기록하고 계속하며 5회 연속 실패하면 멈춘다. 결과는 표준 출력으로 나온다. A는 초안, B는 LLM 단독, C는 초안과 LLM, D는 C에 이전 번역 쌍, E는 D에 채팅을 추가한다. D와 E는 별도 히스토리를 쓴다. 단독 효과 비교 시 용어 사전은 비워 둔다. 정답과 비교해 의미, 구어체, 은어·게임 표현, 이름, 문맥 일관성 및 원문에 없는 사실을 평가한다. 모의 실행 결과를 품질 점수로 사용하지 않는다.

### 2027-01-01 번역 품질 비교

한국어 자막이 있는 편집 영상의 일본어 자막 39문장(452자)을 DeepL과 ChatGPT 구독의 gpt-6-luna로 번역했다. LLM 요청 156건이 모두 성공했고 입력 23,721토큰, 출력 3,455토큰이었다. 방식을 가리고 순서를 섞은 뒤 AI 한 명이 0~2점으로 채점했다(2 자연스럽고 정확, 1 뜻은 통하나 어색, 0 오역). 사람의 검토는 거치지 않았다.

| 방식 | 평균 | 2/1/0점 문장 | 지연 P50/P95 ms |
|---|---:|---:|---:|
| A. DeepL 초안 | 1.51 | 25/9/5 | 362/473 |
| B. LLM 단독 | 1.92 | 36/3/0 | 1298/2144 |
| C. DeepL + LLM 보정 | 1.64 | 28/8/3 | 1710/2741 |
| D. C + 이전 번역 | 1.79 | 33/4/2 | 1774/2951 |
| E. D와 같은 조건 | 1.82 | 33/5/1 | 1637/2520 |

- 지연은 번역 요청만 잰 값이며 C~E에는 DeepL 시간이 포함된다. 음성 인식과 표시 시간은 제외했다.
- LLM을 쓴 방식은 A보다 나빠진 문장이 없었다. C는 B보다 나은 문장이 없고 8문장이 나빴다. 초안의 오역을 LLM이 그대로 따르는 경우가 있었다.
- 이전 번역을 주면 C보다 5문장이 나아지고 나빠진 문장은 없었다. B에는 이전 번역을 주지 않아 그 효과는 모른다.
- 채팅이 없는 자료라 E는 D의 반복 실행이다. 채팅의 효과는 평가하지 못했다.
- 표본이 작고 오류 없는 자막 원문을 썼다. 음성 인식 오류가 섞인 방송에서는 결과가 다를 수 있다.

## Phase 5 · 확장과 통신

기존 HTTP를 유지하고 직전 프레임 재전송, 순서 확인, Origin 형식 검사, 선택형 채팅과 자막 표시 설정을 추가했다. HTTP 전송 대기가 100ms 주기에 묶이는 제약은 남아 있다. 별도 WebSocket 서버는 도입하지 않았다.

```powershell
node tests/chat/BrowserSmoke.cjs out/live
```

선택 테스트는 playwright-core와 해당 Chromium 설치가 필요하다. 실제 MV3 팝업의 네트워크 모듈과 C++ 테스트 서버를 사용한다. 브라우저 안의 두 플랫폼 DOM은 로컬 모사이며 콘텐츠 메시지와 인식·번역을 대체한다. 작성자 제외, 채팅 전달, 초안·보정 순서와 Shadow DOM 출력을 검증했다. 이와 별도로 아래 시험은 격리된 Chromium에서 확장 액션을 실행하고 실제 탭에서 로컬 WAV를 재생한다. 확장 권한, tabCapture, Offscreen Document, AudioWorklet, 실제 모델 서버, 자막 렌더링, 전체 화면 진입과 복귀, 캡처 종료까지 확인한다. 공개 방송 사이트의 현행 DOM이나 방송 음질은 이 시험으로 검증할 수 없다.

```powershell
node tests/command/extension/TabCapture.cjs out/live core/models/ggml-base.bin path/to/japanese-16khz-mono.wav out/live/extension
```

Playwright의 기본 음소거 옵션을 해제하므로 시험 중 소리가 날 수 있다. 새 테스트 프로필에만 확장 액션 자동화 옵션을 사용한다. CMake에서 OVERLAYTRANS_TAB_WHISPER, OVERLAYTRANS_TAB_WAV 두 경로를 지정하면 browser.real_tab_capture가 등록된다. 실행 시 Node에서 playwright-core를 로드할 수 있어야 한다.

## Phase 6 · Hailo-8

`tests/speech/HailoReadiness.ps1`에서 인식된 정상 장치 0개, CLI 없음, HEF 0개였다. [Hailo 공식 예제](https://github.com/hailo-ai/hailo-apps/blob/main/hailo_apps/python/standalone_apps/speech_recognition/whisper_pipeline.py)는 인코더·디코더와 호스트 전처리를 함께 사용한다. 현재 Windows에서 일본어 가중치, 텐서 형상, 드라이버와 SDK 조합을 검증할 수 없어 Hailo 추론 및 하이브리드 백엔드는 구현하지 않았다. CPU와 Vulkan에는 관련 종속성이 없다.

## Phase 7 · 패키징

당시 전체 CTest와 음성·번역 비활성 서버 빌드의 CTest가 통과했고, 패키지에서 실제 SRT 생성을 확인했다. 현재 테스트 결과는 [출시 기준](release-2.0.0.md)에 있다.

```powershell
cmake --build out/live --config Release
ctest --test-dir out/live -C Release --output-on-failure
cmake --install out/live --config Release --prefix out/OverlayTrans-Windows-x64 --component OverlayTrans
```

전체 빌드 방법은 [기존 빌드 안내](reimplementation.md)에 있다. 패키지에는 실행 파일, 확장, 안내와 라이선스만 포함한다.
