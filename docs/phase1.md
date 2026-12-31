# 실시간 처리와 성능 측정

## 실행

[기존 빌드 안내](reimplementation.md)의 CMake 옵션을 사용한다. 검증에 사용한 Windows x64 Release 빌드는 Ninja, Vulkan, 로컬 번역 및 API 번역을 활성화했다. 아래 명령은 저장소 루트에서 실행한다. 모델 파일은 따로 준비한다.

```powershell
$env:OVERLAYTRANS_WHISPER_GPU = '0'
./out/phase1/overlaytrans.exe live core/models/ggml-base.bin core/models/gemma-3-1b-it-Q4_K_M.gguf ja Korean 0
```

Chrome에서 `out/phase1/extension`을 압축 해제된 확장으로 로드하고 출력된 포트와 페어링 토큰으로 연결한다. 포트 0은 빈 포트를 선택한다. CPU 실행 시 GPU 환경 변수를 지운다.

## 처리와 제한

`network/LivePipeline`이 한 탭의 100ms PCM 입력, 발화 큐, 인식 결과 큐, 자막 큐를 관리한다. 전용 C++20 작업 스레드 두 개가 각각 인식과 번역을 담당한다. 모델 호출 중에는 세션 잠금을 해제한다. 번역은 한 번에 하나씩 요청해 순서를 보장한다. 기존 HTTP, Whisper, llama.cpp, WinHTTP와 모델 재사용 방식을 유지한다.

- 확정 발화는 처리 중인 작업과 전송 대기 자막을 합해 8개까지 보존한다. 초과하면 기존 작업을 유지하고 새 확정 발화의 번호와 시간 범위를 보고한다. 오디오 상한은 확정 발화 8개 기준 12.8 MB이며 녹음 중 버퍼와 중간 작업, 모델 메모리는 별도다.
- 로컬 번역은 동일 발화의 중간 작업을 최신 버전으로 교체한다. 실행 중이던 이전 버전의 결과도 제외한다. 외부 API 모드는 중간 오디오 복사와 중간 번역 요청을 생략한다.
- 서버가 마지막 유성 프레임을 받은 뒤 8초가 지나면 결과를 만료시킨다. 과부하, 확정 발화 만료, 처리 예외는 서버 콘솔과 다음 오디오 응답의 `X-Overlay-Warning`에 표시한다. 여러 경고가 쌓이면 헤더는 마지막 항목만 전한다. 확장은 배지에 !를 표시하고 팝업에서 시간 범위를 확인할 수 있다.
- 세션을 삭제하거나 마지막 프레임 이후 5초 이상 지나 새 세션이 시작되면 대기 작업을 폐기한다. 실행 중인 동기 호출은 반환 시 결과를 버린다. 같은 단계의 새 작업은 해당 호출이 끝날 때까지 기다릴 수 있다. 이미 시작된 유료 요청은 과금될 수 있다.

## 기존 통신과 추가 필드

일반 `POST /v1/live`는 기존 v1 JSON 또는 204를 유지한다. 요청 헤더 `X-Overlay-Events: 1`을 추가하면 JSON에 다음 필드가 포함된다.

| 필드 | 의미 |
|---|---|
| session_id | 서버에서 발급한 세션 ID. 클라이언트 검증 후 화면에 전달하지 않는다. |
| segment_id, revision | 세션 내 발화 번호와 발화 내 버전. 각각 1부터 시작하며 중간 버전 생략 가능 |
| status | partial 또는 final |
| start_ms, end_ms | 첫 프레임 기준 100ms 단위 유성 구간. 시작 포함, 끝 제외 |
| duration_ms | 기존 모델 입력 길이. 프리롤과 종료 무음 포함 |
| expires_in_ms | 서버 전송 시점 기준 남은 표시 시간 |

`GET /v1/live/metrics`에는 기존 Bearer 인증과 `X-Overlay-Session`이 모두 필요하다. 오디오와 텍스트는 반환하지 않는다. 시간은 서버의 단조 시계로 측정한다.

- stt_wait_ms, translation_wait_ms, dispatch_wait_ms는 각 단계의 대기 시간이다. 자막이 다음 POST를 기다리는 시간도 포함된다.
- stt_ms, translation_ms는 단계별 실행 시간이다. rtf는 각 인식 실행 시간을 해당 입력 길이로 나눈 값이다. 중간 결과도 포함한다.
- from_start_ms와 from_end_ms는 확정 자막만 집계한다. 첫 유성 프레임 수신 시각에서 100ms를 뺀 값과 마지막 유성 프레임 수신 시각을 각각 기준으로 삼아 서버가 응답 자막을 꺼낼 때까지 측정한다. 종료 무음 대기는 포함한다. 브라우저 캡처, 업로드 전 대기와 화면 렌더링은 측정 범위 밖이다.
- count는 세션 누적 건수다. mean과 p50/p95/p99는 최근 최대 256건을 대상으로 하며 백분위수는 nearest-rank 방식이다. 빈 창에서는 0을 반환한다.
- dropped는 상한 초과 확정 발화, expired는 만료, failed는 처리 오류, merged는 오래된 중간 결과, delivered는 전송 대상으로 꺼낸 자막 수다. peak_finals와 pending_finals는 확정 작업 최고치와 현재 개수다. audio_queue, translation_queue, cue_queue는 각 대기열 길이다.

## 검증과 재현

```powershell
ctest --test-dir out/phase1 --output-on-failure
python tests/network/LiveBenchmark.py out/phase1/overlaytrans.exe core/models/ggml-base.bin core/models/gemma-3-1b-it-Q4_K_M.gguf build/issue77-ninja/japanese-speech.wav --repeat 2 --drain 4
```

Python은 테스트 도구에만 필요하다. 16kHz 모노 PCM16 WAV를 지정한다. 반복마다 무음 500ms를 추가하고 마지막에 지정한 초만큼 무음을 보내 자막을 수신한다. 출력은 첫 전송 준비부터 응답 수신까지의 초, 발화 번호, 상태, 모델 입력 길이(ms), 세션 통계다. API 선택자를 사용하면 인식 문장이 외부로 전송되며 과금될 수 있다.

### RX 6600에서 측정한 결과

6초 일본어 샘플, Whisper Base Vulkan, Gemma 3 1B Q4_K_M CPU 조합이다. 변경 전은 같은 작업 트리에서 기존 단일 Worker를 사용한 실행 파일이다.

| 실험 | 변경 전 | 변경 후 |
|---|---|---|
| 실시간 재생 2회 반복, 첫 번째 실행 | 자막 4개, 첫 응답 4.391초 | 4개, 5.110초 |
| 같은 조건 두 번째 실행 | 4개, 4.313초 | 4개, 4.407초 |
| 15배속 압력 시험 1회 | 5개 | 8개, 발화 1~8 순서대로 수신 |

실시간 두 실행에서 신규 서버의 발화 종료 기준 평균은 각각 1.197초, 1.018초였다. 첫 실행의 STT 최대값이 852ms였고 두 번째 실행에서는 119ms였다. 적은 표본으로 초기 지연 차이의 원인이나 일반적인 속도 향상을 판단하기 어렵다.

압력 시험은 위 명령의 끝을 `--repeat 4 --speed 15 --drain 6`으로 변경한다. 100ms 프레임의 전송 간격만 줄인다. 새 서버에서 확정 작업 최고치는 5개, 평균 번역 대기는 524ms, 인식 대기는 0.026ms였고 종료 시 모든 큐가 비었다. 이 실험의 시간값은 실제 방송 지연을 나타내지 않는다.

자동 테스트는 가짜 인식·번역 함수를 이용해 번역이 멈춘 상태에서 STT 진행, 8개 순서 보장, 9번째 과부하 경고, 중간 작업 병합, 시간 만료, 예외 후 회복과 세션 교체를 검증한다. 별도 HTTP 테스트는 실서버의 인증과 응답 필드를 확인한다. 실제 플랫폼 화면과 외부 API, 장시간 메모리 사용량은 추가 검증이 필요하다.
