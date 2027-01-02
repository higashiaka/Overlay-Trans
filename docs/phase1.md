# 실시간 처리와 성능 측정

## 실행

[기존 빌드 안내](reimplementation.md)의 CMake 옵션을 사용한다. Whisper 모델은 따로 준비한다. 아래 명령은 저장소 루트에서 실행한다. 번역은 외부 서비스를 사용한다. 인식한 텍스트가 선택한 서비스로 전송되며 과금될 수 있다.

번역 방식을 확장에서 선택하려면 모델과 포트만 지정한다. API 키 등록은 [실시간 사용 안내](live.md)를 따른다.

```powershell
$env:OVERLAYTRANS_WHISPER_GPU = '0'
./out/gpu-api/overlaytrans.exe live core/models/ggml-base.bin 0
```

DeepL을 명령에서 고정하려면 `DEEPL_API_KEY`를 설정한 뒤 실행한다.

```powershell
./out/gpu-api/overlaytrans.exe live core/models/ggml-base.bin '@deepl' ja KO 0
```

경로는 Ninja 단일 구성 빌드 기준이다. Visual Studio 빌드에서는 `out/gpu-api/Release/overlaytrans.exe`를 사용한다. Chrome에서 `out/gpu-api/extension`을 압축 해제된 확장으로 로드하고 출력된 포트와 페어링 토큰으로 연결한다. 포트 0은 빈 포트를 선택한다. CPU 실행 시 GPU 환경 변수를 지운다.

## 처리와 제한

`network/LivePipeline`이 한 탭의 100ms PCM 입력, 발화 큐, 인식 결과 큐, 자막 큐를 관리한다. 전용 C++20 작업 스레드 세 개가 각각 인식, 번역(초안), LLM 보정을 담당한다. 모델과 API 호출 중에는 세션 잠금을 해제한다. 초안과 보정은 각각 한 번에 하나씩 요청한다. Whisper 모델은 세션 동안 재사용하고 외부 요청에는 WinHTTP를 사용한다.

- 확정 발화는 초안 처리까지 8개로 제한한다. 보정은 실행 1개와 대기 3개, 전송 대기는 16개로 별도 제한한다. 전송 대기가 가득 차면 가장 오래된 결과를 버린다. 확정 발화가 초과하면 기존 작업을 유지하고 새 확정 발화의 번호와 시간 범위를 보고한다. 오디오 상한은 확정 발화 8개 기준 12.8 MB이며 녹음 중 버퍼와 중간 작업, 모델 메모리는 별도다.
- 중간 인식을 켜면 같은 발화의 이전 중간 작업을 최신 버전으로 교체하고, 늦게 끝난 이전 결과는 제외한다. 외부 번역은 확정 발화만 요청한다. 예외로 AlignAtt와 ‘확정된 문장부터 DeepL로 먼저 번역’을 함께 켜면 발화당 한 번 먼저 요청할 수 있다.
- 서버가 마지막 유성 프레임을 받은 뒤 8초가 지나면 결과를 만료시킨다. 과부하, 확정 발화 만료, 처리 예외는 서버 콘솔과 다음 오디오 응답의 `X-Overlay-Warning`에 표시한다. 여러 경고가 쌓이면 헤더는 마지막 항목만 전한다. 확장은 배지에 !를 표시하고 팝업에서 시간 범위를 확인할 수 있다.
- 세션을 삭제하거나 마지막 프레임 이후 5초 이상 지나 새 세션이 시작되면 대기 작업을 폐기한다. 실행 중인 동기 호출은 반환 시 결과를 버린다. 같은 단계의 새 작업은 해당 호출이 끝날 때까지 기다릴 수 있다. 이미 시작된 유료 요청은 과금될 수 있다.

## 기존 통신과 추가 필드

일반 `POST /v1/live`는 기존 v1 JSON 또는 204를 유지한다. 요청 헤더 `X-Overlay-Events: 1`을 추가하면 JSON에 다음 필드가 포함된다.

| 필드 | 의미 |
|---|---|
| session_id | 서버에서 발급한 세션 ID. 클라이언트 검증 후 화면에 전달하지 않는다. |
| segment_id, revision | 세션 내 발화 번호와 발화 내 버전. 각각 1부터 시작하며 중간 버전 생략 가능. 직전 발화의 번역은 다음 발화의 자막보다 늦게 올 수 있다 |
| status | partial 또는 final |
| start_ms, end_ms | 첫 프레임 기준 100ms 단위 유성 구간. 시작 포함, 끝 제외 |
| duration_ms | 기존 모델 입력 길이. 프리롤과 종료 무음 포함 |
| engine | 자막 출처. original, deepl, llm 등 |
| latency_ms | 서버가 계산한 자막 지연 시간 |
| expires_in_ms | 서버 전송 시점 기준 남은 표시 시간 |

`GET /v1/live/metrics`에는 기존 Bearer 인증과 `X-Overlay-Session`이 모두 필요하다. 오디오와 텍스트는 반환하지 않는다. 시간은 서버의 단조 시계로 측정한다.

- stt_wait_ms, translation_wait_ms, dispatch_wait_ms는 각 단계의 대기 시간이다. 자막이 다음 POST를 기다리는 시간도 포함된다.
- stt_ms, translation_ms는 단계별 실행 시간이다. rtf는 각 인식 실행 시간을 해당 입력 길이로 나눈 값이다. 중간 결과도 포함한다.
- from_start_ms와 from_end_ms는 확정 자막만 집계한다. 첫 유성 프레임 수신 시각에서 100ms를 뺀 값과 마지막 유성 프레임 수신 시각을 각각 기준으로 삼아 서버가 응답 자막을 꺼낼 때까지 측정한다. 종료 무음 대기는 포함한다. 브라우저 캡처, 업로드 전 대기와 화면 렌더링은 측정 범위 밖이다.
- count는 세션 누적 건수다. mean과 p50/p95/p99는 최근 최대 256건을 대상으로 하며 백분위수는 nearest-rank 방식이다. 빈 창에서는 0을 반환한다.
- dropped는 상한 초과 확정 발화, expired는 만료, failed는 처리 오류, merged는 오래된 중간 결과, delivered는 전송 대상으로 꺼낸 자막 수다. late는 다음 발화가 표시된 뒤에 보낸 직전 발화의 번역, stale은 그보다 늦어 버린 결과 수다. peak_finals와 pending_finals는 확정 작업 최고치와 현재 개수다. audio_queue, translation_queue, cue_queue는 각 대기열 길이다.

## 검증과 재현

```powershell
ctest --test-dir out/gpu-api --output-on-failure
$env:DEEPL_API_KEY = '<본인 키>'
python tests/network/LiveBenchmark.py out/gpu-api/overlaytrans.exe core/models/ggml-base.bin '@deepl' path/to/japanese-16khz-mono.wav --target KO --repeat 2 --drain 4
```

Python은 테스트 도구에만 필요하다. 16kHz 모노 PCM16 WAV를 지정한다. 반복마다 무음 500ms를 추가하고 마지막에 지정한 초만큼 무음을 보내 자막을 수신한다. 출력은 첫 전송 준비부터 응답 수신까지의 초, 발화 번호, 상태, 모델 입력 길이(ms), 세션 통계다. 인식 문장이 DeepL로 전송되며 과금될 수 있다. 외부 전송 없이 지연을 비교하려면 [성능 보고서](live-performance.md)의 `live_replay`를 사용한다.

`--speed 15`를 지정하면 100ms 프레임의 전송 간격만 줄여 대기열을 시험한다. 외부 API로 실행하면 짧은 시간에 요청이 몰리므로 주의한다. 이때의 시간값은 실제 방송 지연을 나타내지 않는다.

자동 테스트는 가짜 인식·번역 함수를 이용해 번역이 멈춘 상태에서 STT 진행, 8개 순서 보장, 9번째 과부하 경고, 중간 작업 병합, 시간 만료, 예외 후 회복과 세션 교체를 검증한다. 별도 HTTP 테스트는 실서버의 인증과 응답 필드를 확인한다. 이후 검증 결과는 [실시간 검증 기록](validation-live.md)과 [성능 보고서](live-performance.md)에 있다. 실제 방송 사이트와 장시간 메모리 사용량은 추가 검증이 필요하다.
