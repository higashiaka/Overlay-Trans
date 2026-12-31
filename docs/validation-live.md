# 실시간 번역 검증 기록

기존 [Phase 1 결과](phase1.md) 이후 개발분을 기록한다. 최종 Windows x64 Release 빌드는 out/live에 구성했다. 기존 out/rewrite, out/gpu-api의 upstream 소스 캐시를 사용했다. legacy 의존성과 배포 설정은 사용하지 않았다. 사용 방법은 [실시간 안내](live.md)를 참고한다.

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

DeepL 초안, [OpenAI 구조화 출력](https://developers.openai.com/api/docs/guides/structured-outputs), 문맥·용어 사전 및 응답 검사를 연결했다. 테스트는 모의 제공자로 정상, 잘못된 ID, 거절·실패, 이전 기록, 필터링, 표시 모드 및 원문 전환을 검증했다. 키가 설정되지 않아 실제 요청과 품질·청구액은 확인하지 않았다.

```powershell
./out/live/translation_compare.exe tests/translation/Comparison.jsonl
```

각 줄에 ja, end_ms, chat 배열을 제공한다. 기본 실행은 외부 전송 없이 입력 구성을 출력한다. 명시적으로 --paid를 붙이면 한 줄당 DeepL 초안 한 건을 공유하고 OpenAI 네 건을 요청한다. 결과는 표준 출력으로 나온다. A는 초안, B는 LLM 단독, C는 초안과 LLM, D는 C에 이전 번역 쌍, E는 D에 채팅을 추가한다. D와 E는 별도 히스토리를 쓴다. 단독 효과 비교 시 용어 사전은 비워 둔다. 정답과 비교해 의미, 구어체, 은어·게임 표현, 이름, 문맥 일관성 및 원문에 없는 사실을 평가한다. 모의 실행 결과를 품질 점수로 사용하지 않는다.

## Phase 5 · 확장과 통신

기존 HTTP를 유지하고 직전 프레임 재전송, 순서 확인, Origin 형식 검사, 선택형 채팅과 자막 표시 설정을 추가했다. HTTP 전송 대기가 100ms 주기에 묶이는 제약은 남아 있다. 별도 WebSocket 서버는 도입하지 않았다.

```powershell
node tests/chat/BrowserSmoke.cjs out/live
```

선택 테스트는 playwright-core와 해당 Chromium 설치가 필요하다. 실제 MV3 팝업의 네트워크 모듈과 C++ 테스트 서버를 사용한다. 브라우저 안의 두 플랫폼 DOM은 로컬 모사이며 콘텐츠 메시지와 인식·번역을 대체한다. 작성자 제외, 채팅 전달, 초안·보정 순서와 Shadow DOM 출력을 검증했다. 이와 별도로 아래 시험은 격리된 Chromium에서 확장 액션을 실행하고 실제 탭에서 로컬 WAV를 재생한다. 확장 권한, tabCapture, Offscreen Document, AudioWorklet, 실제 모델 서버, 자막 렌더링, 전체 화면 진입과 복귀, 캡처 종료까지 확인한다. 공개 방송 사이트의 현행 DOM이나 방송 음질은 이 시험으로 검증할 수 없다.

```powershell
node tests/command/extension/TabCapture.cjs out/live core/models/ggml-base.bin core/models/gemma-3-1b-it-Q4_K_M.gguf build/issue77-ninja/japanese-speech.wav
```

Playwright의 기본 음소거 옵션을 해제하므로 시험 중 소리가 날 수 있다. 새 테스트 프로필에만 확장 액션 자동화 옵션을 사용한다. CMake에서 OVERLAYTRANS_TAB_WHISPER, OVERLAYTRANS_TAB_GGUF, OVERLAYTRANS_TAB_WAV 세 경로를 지정하면 browser.real_tab_capture가 등록된다. 실행 시 Node에서 playwright-core를 로드할 수 있어야 한다.

같은 6초 일본어 WAV를 실제 탭에 재생했을 때 패키지의 Small + Gemma 3 4B Overlay는 5.469초, Large V3 Turbo Q5_0 + 같은 4B는 6.491초에 첫 자막을 표시했다. 각 1회로 재생 시작부터 첫 DOM 표시까지 측정했다. 발화 종료부터 센 값이 아니며 입력의 무음 구간을 포함한다.

초기 Gemma 1B가 첫 발화를 다른 언어로 출력했다. 일본어 문장 8개에서 기존 한글 포함 응답은 5개, 첫 결과에 한글이 없을 때 한 번 더 생성하는 변경 후에는 8개였다. 의미가 잘못된 번역도 있었으며 한글 포함 여부는 품질 점수가 아니다. 아래 40건의 속도 표는 이 재시도를 추가하기 전의 비교다.

## Phase 6 · Hailo-8

`tests/speech/HailoReadiness.ps1`에서 인식된 정상 장치 0개, CLI 없음, HEF 0개였다. [Hailo 공식 예제](https://github.com/hailo-ai/hailo-apps/blob/main/hailo_apps/python/standalone_apps/speech_recognition/whisper_pipeline.py)는 인코더·디코더와 호스트 전처리를 함께 사용한다. 현재 Windows에서 일본어 가중치, 텐서 형상, 드라이버와 SDK 조합을 검증할 수 없어 Hailo 추론 및 하이브리드 백엔드는 구현하지 않았다. CPU와 Vulkan에는 관련 종속성이 없다.

## Phase 7 · 로컬 성능과 패키징

Base Vulkan + Gemma 3 1B Q4_K_M CPU로 아래 실험을 로컬 번역 컨텍스트 재사용 전후 각각 실행했다. 재사용 시 발화마다 토큰 기억을 제거하고 물리 배치 크기를 128로 조정했다. 각 실행에서 확정 40개 수신, 누락·만료·예외 0개였다.

```powershell
python tests/network/LiveBenchmark.py out/live/overlaytrans.exe core/models/ggml-base.bin core/models/gemma-3-1b-it-Q4_K_M.gguf build/issue77-ninja/japanese-speech.wav --repeat 20 --drain 5
```

| 항목 | 이전 평균 | 변경 후 평균 | 변경 후 P50 | P95 | P99 |
|---|---:|---:|---:|---:|---:|
| STT ms | 114.1 | 114.4 | 114.0 | 118.1 | 118.9 |
| 번역 ms | 338.2 | 259.6 | 270.0 | 287.7 | 393.0 |
| 시작 기준 ms | 2413 | 2335 | 1889 | 2914 | 3008 |
| 종료 기준 ms | 1008 | 931 | 900 | 1011 | 1089 |

10초 간격 프로세스 표본에서 작업 집합은 이전 905~965 MiB, 변경 후 959~961 MiB였다. 전용 메모리는 이전 897~1831 MiB, 변경 후 1438~1441 MiB였다. 재사용으로 대기 중에도 더 많은 메모리를 유지한다. 각 실험은 약 135초로 수 시간 안정성을 입증하지 않는다. 처리 시간이 짧은 음성 한 개의 반복 결과이므로 실제 방송에 일반화하지 않는다.

실제 탭 캡처를 포함한 전체 CTest 11건과 별도 음성·번역 비활성 서버 빌드의 CTest 6건이 통과했다. 패키지에서 실제 SRT 생성과 15배속 큐 시험 8건의 순서 보존도 검증했다.

```powershell
cmake --build out/live --config Release
ctest --test-dir out/live -C Release --output-on-failure
cmake --install out/live --config Release --prefix out/OverlayTrans-Windows-x64 --component OverlayTrans
```

전체 빌드 방법은 [기존 빌드 안내](reimplementation.md)에 있다. 패키지에는 실행 파일, 확장, 안내와 라이선스만 포함한다.
