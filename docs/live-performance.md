# Overlay-Trans 실시간 자막 측정 보고서

2026-12-29에 확장 0.4.0으로 측정한 기록이다. 사용 방법은 현재 버전에 맞게 갱신했다. 0.5.4의 지연은 같은 조건으로 다시 측정하지 않았다.

## 사용 권장값

웨일에서 등록된 `out/studio/extension`을 다시 로드하고 확장 관리 화면에서 0.5.4를 확인한다. 실행 폴더는 `out/OverlayTrans-Cloud`이며 서버도 확장과 같은 버전으로 갱신한다. 프로젝트 루트에서 실행한다.

```powershell
.\out\OverlayTrans-Cloud\Start-Live.ps1 -ModelDirectory .\core\models -ReviewWithChat
```

API 키는 확장의 **외부 API · ChatGPT 연결**에서 등록한다. 구독 보정은 계정 확인 및 YES 동의 후 사용한다. 자동 연결이 꺼져 있으면 로컬 연결 코드를 팝업에 입력한다. 코드를 타인에게 공유하지 않는다. 방송을 바꿀 때는 현재 세션을 중지하고 새 탭에서 시작한다.

- 방송에는 Large v3 Turbo Q5, Vulkan 0, 동적 문맥 끄기, 적응 감지, 400ms 무음, 최대 8초를 권장한다. 2026-12-31 비교에서 오류율이 가장 낮았다.
- 동적 문맥은 약 1초 빠르지만 짧은 발화의 오인식과 누락이 크게 늘어 권장하지 않는다. 이전 판의 Kotoba와 동적 문맥 권장은 낭독 음성만으로 정한 것이라 철회한다.
- 발화가 길어도 즉시 원문을 보고 싶으면 중간 인식을 2.5초로 켠다.
- 자동 보정은 명확한 맞장구와 인사 일부를 생략한다. 공백이나 길이만으로 생략하지 않는다. 단어장이 활성화되어 있으면 안전하게 보정을 우선한다. 문맥 비용은 UTF-8 바이트로 제한한다. 실제 모델 토큰 수는 응답 usage에서 집계한다.

## 2026-12-31 발화 분리와 설정 비교

자막이 있는 편집 영상 6개, 약 12분을 `segment_replay`로 처리했다. 지연은 발화 종료부터 인식 완료까지이고 번역은 포함하지 않는다. 배경 음악, 겹친 음성, 편집된 자막 때문에 CER은 설정끼리 비교할 때만 쓴다.

기존에는 배경 음악이 있으면 쉼을 찾지 못해 104개 발화 중 80개가 8초에서 잘렸다. 적응 모드는 이제 최근 8초의 배경과 음성 크기를 비교해 쉼을 찾고, 길이 제한에 걸리면 마지막 약 3초 중 가장 조용한 지점에서 나눈다. 나머지 소리는 다음 발화로 넘긴다. 같은 영상에서 164개 발화 중 37개만 제한에 걸렸다.

| 모델 · 문맥 | CER 이전 | CER 변경 후 | P50 이전 → 후 ms | P95 이전 → 후 ms |
|---|---:|---:|---:|---:|
| Large v3 Turbo Q5 · 전체 | 49.16% | **42.85%** | 1381 → 1679 | 2396 → 3578 |
| Large v3 Turbo Q5 · 동적 | 48.61% | 57.27% | 305 → 587 | 1463 → 2752 |
| Kotoba v2 Q5 · 전체 | 56.03% | 50.00% | 1349 → 1660 | 1728 → 3323 |
| Kotoba v2 Q5 · 동적 | 56.25% | 64.67% | 289 → 512 | 599 → 2363 |

- 전체 문맥은 두 모델 모두 오류율이 약 6%p 줄었다. 동적 문맥은 발화가 짧아지면서 두 모델 모두 8%p 이상 나빠졌다.
- P50 증가에는 쉼을 확인하는 400ms가 들어 있다. 강제로 자른 발화는 이 대기가 0으로 기록되지만 앞부분은 최대 8초를 기다린다. P95 증가는 발화가 늘고 조용한 지점까지 되돌아가 자르기 때문으로 추정한다.
- 5초 이상 발화에만 동적 문맥을 쓰는 조합은 Turbo 47.56%, Kotoba 55.38%였고 P50은 거의 줄지 않아 적용하지 않았다.
- Twitch 원본 음성 5개, 각 90초는 이전과 변경 후의 발화 구간이 같았고 강제 잘림도 없었다. 전체 문맥 Turbo는 P50/P95 1729/1841ms, 동적은 615/5641ms였다. 동적 결과는 전체 문맥 결과와 글자 기준 48% 달랐고 93개 중 14개의 추론이 2.5초를 넘었다. 여유를 5초나 10초로 늘려도 해결되지 않았다.
- Twitch에서 무음 300ms는 400ms보다 종료 감지가 약 100ms 빠르고 발화는 93개에서 97개로 늘었다. 정답이 없어 정확도는 비교하지 못했으므로 기본 400ms를 유지한다.
- AlignAtt와 조기 DeepL은 Kotoba, 변경 전 발화 분리, 고정된 모의 번역 지연으로 92초 음성 하나에서만 비교했다. 초안 P50/P95는 동적 712/2092ms, AlignAtt 605/1396ms, 조기 번역 605/1196ms였고 DeepL 문자 수는 462, 528, 528자였다. 조기 번역은 한 번만 실행되어 기본값을 바꿀 근거가 부족하다.

### 2027-01-01 AlignAtt와 flash attention

Large v3 Turbo Q5, 전체 문맥, RX 6600에서 같은 음성을 AlignAtt 끔/켬으로 번갈아 실시간 재생했다. 편집 영상 6개(약 12분)와 Twitch 원본 3개(각 90초)이며 번역은 DeepL 385ms, LLM 1683ms의 모의 대기다.

| 항목 | 편집 영상 끔 → 켬 | Twitch 끔 → 켬 |
|---|---:|---:|
| 발화 시작 → 첫 원문 P50/P95 ms | 6209/9414 → 3008/5506 | 3201/6204 → 2307/3008 |
| 발화 종료 → 초안 P50/P95 ms | 2112/4009 → 1314/1816 | 2116/2714 → 1316/1415 |
| CER | 43.32% → 43.81% | 정답 없음 |
| 인식 실행 횟수 | 164 → 766 | 50 → 106 |
| LLM 최종 결과가 표시된 발화 | 107/131 → 71/128 | 35/43 → 35/43 |

드롭과 만료는 없었고 대기 중인 확정 발화는 최대 2건이었다. GPU 사용률 평균은 24%에서 30%로 늘었다. 중간에 보여 준 원문이 최종 원문에서 바뀐 경우는 없었다. 확정한 앞부분을 최종 인식에서도 강제하기 때문이며 틀린 글자도 그대로 남을 수 있다.

초안 지연의 차이는 AlignAtt의 효과로 볼 수 없다. AlignAtt는 whisper.cpp의 `flash_attn`을 끄고 일반 인식은 기본값인 켬을 쓰는데, 이 GPU에서는 `flash_attn`이 더 느렸다. AlignAtt 없이 이 설정만 바꾼 `segment_replay` 결과는 다음과 같다. 지연은 발화 종료부터 인식 완료까지다.

| 음성 · 모델 | CER 켬 → 끔 | P50 켬 → 끔 ms | P95 켬 → 끔 ms |
|---|---:|---:|---:|
| 편집 영상 · Large v3 Turbo Q5 | 42.85% → 42.39% | 1679 → 857 | 3578 → 2528 |
| 편집 영상 · Kotoba v2 Q5 | 50.00% → 48.48% | 1660 → 805 | 3323 → 2471 |
| Twitch 5개 · Large v3 Turbo Q5 | 정답 없음 | 1729 → 881 | 1841 → 983 |

이 결과에 따라 `flash_attn`을 끄도록 바꿨다. CPU에서도 6초 음성 하나의 평균 처리 시간이 4스레드 12.8초 → 11.5초, 8스레드 7.4초 → 7.2초로 줄어 함께 껐다. RX 6600 외의 GPU에서는 측정하지 않았다.

변경한 제품 코드로 편집 영상 2개(약 3분)와 Twitch 원본 3개(각 90초)를 AlignAtt 없이 실시간 재생한 결과는 다음과 같다. 변경 전 값은 위 첫 표의 측정에서 같은 음성만 골라 다시 계산했다.

| 항목 | 편집 영상 전 → 후 | Twitch 전 → 후 |
|---|---:|---:|
| 발화 시작 → 첫 원문 P50/P95 ms | 6403/9410 → 5606/8614 | 3201/6204 → 2315/5408 |
| 발화 종료 → 초안 P50/P95 ms | 2110/4011 → 1307/3210 | 2116/2714 → 1316/1416 |
| 발화 종료 → LLM 최종 P50/P95 ms | 3805/5804 → 3013/5010 | 3814/4013 → 3014/3206 |
| CER | 20.45% → 19.95% | 정답 없음 |
| LLM 최종 결과가 표시된 발화 | 30/34 → 30/34 | 35/43 → 36/43 |

드롭, 만료, 처리 실패는 없었다. 이 문서의 다른 일반 인식 측정은 모두 `flash_attn`을 켠 상태의 값이다.

### 2027-01-01 늦게 도착한 번역과 음성 감지 기준

다음 발화의 원문이 먼저 표시되면 직전 발화의 번역이 완료돼도 버려졌다. 이제 직전 발화의 번역은 전송하고 화면은 위쪽 줄에 반영한다. 위와 같은 음성 5개, Large v3 Turbo Q5, 전체 문맥, 모의 번역 대기로 실시간 재생한 뒤, 도착 시각을 화면 표시 코드에 넣어 LLM 결과가 화면에 나온 발화를 셌다.

| 모드 | LLM 결과 표시, 전 → 후 | 버린 결과, 전 → 후 | 초안 P50 전 → 후 ms (편집 영상 / Twitch) |
|---|---:|---:|---:|
| 일반 | 66/77 → 80/81 | 11 → 0 | 1307 → 1309 / 1316 → 1314 |
| AlignAtt | 48/75 → 79/79 | 27 → 0 | 1408 → 1409 / 1316 → 1400 |

발화 수가 늘어난 것은 Silero 음성 감지 기준을 0.45에서 0.3으로 낮췄기 때문이다. 편집 영상 6개를 `segment_replay`로 비교했다.

| 설정 | 빈 결과 / 발화 | CER | P50/P95 ms |
|---|---:|---:|---:|
| 기준 0.45, greedy | 33/164 | 42.39% | 857/2528 |
| **기준 0.3, greedy** | 28/164 | 41.99% | 885/2554 |
| 기준 0.15, greedy | 20/164 | 42.20% | 886/2754 |
| 기준 0.45, beam 3 | 33/164 | 43.44% | 910/2535 |
| 기준 0.45, beam 5 | 33/164 | 43.66% | 920/2664 |

- 0.3에서 새로 인식한 5개 중 4개는 같은 시각의 자막에 말소리가 있었다. Twitch 5개에서는 빈 결과가 9개에서 6개로 줄었지만 정답이 없어 맞는지는 모른다. CER 차이 0.4%p는 작아서 전체 정확도가 나아졌다고 보지 않는다.
- 0.15에서는 음악 구간에서 방송 마무리 인사 같은 헛인식이 나와 적용하지 않았다. beam search도 오류율이 높아 적용하지 않았다.
- ‘확정된 문장부터 DeepL로 먼저 번역’은 전체 문맥에서 93개 발화 중 1개에서만 작동했고 첫 번역 시각과 DeepL 문자 수는 사실상 같았다.

### 2027-01-01 CPU 실행과 밀린 발화

`Start-Live`는 GPU를 지정하지 않아 확장의 장치가 ‘서버 설정’이면 CPU로 인식했다. CPU 4스레드로 Large v3 Turbo Q5를 61분 실행하면 발화 795개 중 716개가 만료되고 79개는 비어 자막이 하나도 나오지 않았다. 이제 `Start-Live`는 Vulkan 0을 기본으로 쓰고 사용할 GPU가 없으면 CPU로 전환한다.

인식이 밀리면 대기 중인 발화가 모두 8초 한도를 조금씩 넘겨 연달아 만료됐다. 이제 최근 인식 시간으로 보아 제때 끝나지 않을 발화는 더 새로운 발화가 기다릴 때 건너뛴다. CPU 12스레드, 2분 음성에서 전달한 자막은 30개 중 2개에서 7개로 늘었다. 이전 빌드에는 `flash_attn`과 음성 감지 기준 변경이 없어 이 차이가 모두 건너뛰기의 효과는 아니다. CPU에서 Turbo는 여전히 실시간에 쓸 수 없으며, 확장은 Vulkan이나 더 작은 모델을 쓰라고 안내한다.

### 1시간 연속 실행

2026-12-31에 Large v3 Turbo Q5, 전체 문맥, RX 6600으로 위 영상을 5회 이어서 61분 동안 실시간 입력했다. 반복 사이에는 세션을 중지하고 다시 시작했다. 로컬 HTTP와 인식만 포함하며 번역과 브라우저는 포함하지 않는다.

- 발화 795개 중 645개를 전달했고 150개는 인식 결과가 비어 있었다. 드롭, 만료, 처리 실패는 0건이다.
- 1분마다 61회 기록한 작업 집합은 최대 127MiB, 커밋은 최대 1460MiB였다. 6분 이후 커밋은 1455~1460MiB, 핸들은 245개 안팎으로 늘지 않았다.
- 대기 중인 확정 발화는 최대 2건이었고 기록 시점의 대기열은 모두 비어 있었다.
- 발화 종료부터 전달까지 세션별 P50은 1.80~1.88초, P95는 3.50~3.80초, 최대 6.01초였다.

2027-01-01에 flash attention을 끄고 음성 검사 기준을 0.3으로 낮춘 빌드로 같은 시험을 반복했다.

| 항목 | 2026-12-31 | 2027-01-01 |
|---|---:|---:|
| 전달 / 전체 발화 | 645 / 795 | 655 / 795 |
| 인식 결과 없음 | 150 | 140 |
| 드롭·만료·처리 실패 | 0 | 0 |
| 종료부터 전달까지 P50 | 1.80~1.88초 | 0.90초 |
| P95 | 3.50~3.80초 | 2.90~2.92초 |
| 최대 | 6.01초 | 5.18초 |
| 최대 작업 집합 | 127MiB | 113MiB |
| 최대 커밋 | 1460MiB | 1589MiB |

커밋은 약 129MiB 늘었지만 6분 이후 1583~1589MiB, 핸들은 246개로 유지됐다. 확정 발화 대기는 최대 2건이었고 마지막 대기열은 비어 있었다. 번역과 브라우저는 이번에도 포함하지 않는다.

## 성능 비교

Windows 11 Pro, MSVC C++20, Ninja Release, whisper.cpp 1.8.2, Vulkan 0 AMD Radeon RX 6600. 기존 방송 39개는 사용자 제공 로그 요약이다. 새 측정은 별도의 로컬 재생으로 실제 방송 전후의 동일 조건 비교가 아니다.

| 평균 ms | 기존 방송 | 새 코드 전체 문맥 | 새 코드 동적 문맥 | 목표 |
|---|---:|---:|---:|---:|
| 종료 감지 | 469 | 395 | 405 | 250–400 |
| STT | 1347 | 1873 | 182 | 500–800 |
| DeepL 큐 대기 | 341 | 0.064 | 0.060 | ≤50 |
| 모의 초안 요청 | 385 | 397 | 393 | ≤400 |
| 모의 LLM 요청 | 1683 | 1688 | 1688 | — |
| 종료부터 초안 전달 | 2690 | 2714 | 999 | 1000–1500 |
| 종료부터 최종 전달 | 4374 | 4201 | 2702 | 2000–3000 |
| 시작부터 최종 전달 | 7510 | 5700 | 4097 | — |

`tests/network/LiveReplay.cpp`로 6초 일본어 음원을 세 차례 실시간 입력했다. 100ms 프레임, 중간 인식 끔, 적응 감지, 400ms 무음, 8초 제한이다. 실제 GPU 추론에 DeepL 385ms와 LLM 1683ms의 고정 모의 대기를 결합했다. 요청·렌더링을 포함한 방송 실측으로 해석할 수 없다. 새 코드의 전체 문맥 측정에는 첫 추론 2723ms가 포함된다. 각각 6개 초안이 전달됐다. 전체 문맥에서는 다음 원문이 먼저 표시되어 최종 1건을 화면에 내보내지 않았고 평균은 실제 전달된 5건 기준이다. 동적 문맥은 6건 모두 전달했다. 동적 문맥 초안/최종 P95는 1001/2803ms다. 두 실험 모두 만료와 용량 초과 드롭은 0건, 보정 큐 최대 1건이다. 장시간 실방송 검증은 남아 있다.

기존에는 한 번역 스레드가 두 제공자를 순서대로 호출했다. 지금은 음성 인식, 초안, 보정에 각 1개 작업 스레드를 둔다. 확정 입력은 초안까지 최대 8건, 보정은 실행 1건과 대기 3건, 발송 대기는 16건으로 제한한다. 모의 첫 보정이 5005ms 지연되는 중 두 번째 발화 생성부터 초안 수신까지 최초 회귀 실행에서 0.15ms였다. 이는 대기 없는 모의 STT와 모의 초안의 스케줄링 결과다. 12개 연속 발화 적체 시험에서도 초안이 계속 진행됐다. 보정 동시성은 1개로 유지했다.

발화 번호와 수정 번호가 뒤로 가면 표시하지 않는다. 이전 세션은 세대 번호로 차단한다. 보정된 번역은 해당 시점의 임시 초안을 대체한다. 늦은 결과도 같은 세션의 후속 문맥에는 쓸 수 있다. 한 공급자당 한 작업이므로 공급자 내부 응답 역전은 구조적으로 발생하지 않는다. 단계 간 역전과 오버레이의 이전 자막 차단을 시험했다.

## 모델 비교

동일한 6초 WAV, 4 CPU 스레드, 각 모델 새 프로세스, 로딩 후 첫 추론과 추가 10회. 다음 표는 첫 번째 비교 실행이다. 10개 표본의 P95와 P99는 모두 최대값이다. 시간 단위는 ms다.

| 모델 | 로딩 | 첫 추론 | 반복 평균 | P50 | P95·P99 | RTF | CER 전체 | 10초 미만 | 10초 이상 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Base | 299 | 363 | 128 | 128 | 132 | .021 | 21.79% | 43/167 | 91/448 |
| Small | 540 | 380 | 379 | 377 | 393 | .063 | 10.73% | 21/167 | 45/448 |
| Large v3 Turbo Q5 | 682 | 1406 | 1405 | 1404 | 1408 | .234 | 3.41% | 4/167 | 17/448 |
| Kotoba v2 Q5 | 590 | 1387 | 1397 | 1390 | 1441 | .233 | 9.11% | 4/167 | 52/448 |
| Kotoba 동적 | 604 | 254 | 253 | 252 | 255 | .042 | 9.11% | 5/167 | 51/448 |

수정 전 실행 파일의 동일 WAV Kotoba 첫 추론은 1934ms, 추가 3회 평균 1305ms였다. 전체 문맥 자체에서 일관된 속도 개선은 확인되지 않았다. whisper.cpp의 mel 처리에는 30초 제로 패딩이 있고 기본 audio_ctx=0은 인코더가 모델 기본 1500개 위치를 쓰게 한다. 짧은 입력에서도 큰 인코더 비용이 남는다. 동적 옵션은 실제 샘플 길이에 2초를 더해 20ms 단위로 환산하고 128개 단위로 올림해 모델 상한에서 제한한다. 기본 greedy, no_context, no_timestamps, temperature_inc 0.2 및 기본 토큰 제한을 유지했다. 디코더의 토큰 수와 폴백 횟수는 결과에 따라 달라진다. 같은 모델과 장치에서 컨텍스트와 기본 state를 재사용한다. 인코더와 디코더의 독립 시간은 계측하지 않았다.

정답은 [Google FLEURS ja_jp](https://huggingface.co/datasets/google/fleurs) validation의 서로 다른 ID 12개다. 1519, 1608, 1607, 1634, 1625, 1572, 1604, 1575, 1628, 1598, 1596, 1589를 사용했다. Cer.py와 같은 NFKC, 공백 및 구두점 제외 후 편집 거리이며 10초 미만 5개, 이상 7개다. 방송 정확도와 통계적 비열등성은 확인되지 않았다. 모든 모델에서 6초 디지털 무음을 직접 넣으면 비어 있지 않은 결과가 나왔다. 실제 파이프라인에서는 무음으로 인식 작업을 만들지 않는다. 큰 음악과 말소리를 완전히 분리하는 기능은 없다.

### 자원 측정 반복 실행

| 모델 | 반복 평균 ms | CPU % | GPU % 중앙값 | 최대 작업 집합 MiB | DXGI 로컬 MiB |
|---|---:|---:|---:|---:|---:|
| Base | 166 | 1.33 | 93 | 112 | 357 |
| Small | 490 | 1.20 | 94 | 137 | 820 |
| Large v3 Turbo Q5 | 1737 | 0.88 | 100 | 110 | 813 |
| Kotoba | 1704 | 0.91 | 100 | 111 | 758 |
| Kotoba 동적 | 382 | 1.07 | 93 | 111 | 753 |

CPU는 반복 구간의 프로세스 CPU 시간을 논리 프로세서 24개로 정규화했다. GPU는 Windows GPU 엔진 카운터에서 해당 PID의 가장 높은 엔진 값을 표본별로 취한 중앙값이다. 로딩과 무음 시험이 섞이고 일부 표본은 100%를 넘는 계측 오차가 있어 추세로만 본다. VRAM은 프로세스의 DXGI 로컬 메모리 조회값이며 최고치가 아니다. 수정 전 Kotoba 최대 작업 집합은 182MiB, DXGI 로컬은 758MiB였다. 기존 CPU/GPU 사용률은 수집되지 않았다. 부하와 시점별로 속도 차이가 크다.

## 구독 및 채팅 검증

기존 로그인에서 계정의 표시 가능 모델 9개를 확인했다. 동의받은 합성 문장만 모델당 1회 전송했다. [GPT-6 Luna](https://developers.openai.com/api/docs/models/gpt-6-luna)와 [GPT-5.6 Luna](https://developers.openai.com/api/docs/models/gpt-5.6-luna) 모두 reasoning.effort=none, max_output_tokens=256으로 정상 완료했고 입력 82, 출력 30토큰이었다. 각각 첫 텍스트/완료는 1783/1829ms와 1227/1703ms였다. Node에서 직접 측정해 로컬 HTTP 브리지 왕복은 제외했다. 단건 결과로 우열을 판단하거나 기본 모델을 변경하지 않았다. 실제 DeepL 호출은 하지 않았다.

기존 웨일 Profile 1은 studio 확장을 가리키고 실행 스크립트는 Cloud 폴더에만 프리셋을 기록했다. 이 불일치를 수정했다. 이전 수집기는 지원하지 않는 사이트에서 조용히 종료하고 일부 Twitch DOM과 늦게 추가되는 텍스트 노드를 놓칠 수 있었다. 현재는 오류, 채팅창 여부, 최근 수집 수, 서버 수신 수, 선택 수와 시간을 구분한다. Chromium에서 Twitch 및 YouTube 모의 DOM을 시험했고 별도 통합 시험에서 지연 생성한 YouTube iframe → MV3 → 실제 탭 오디오 → 네이티브 서버 → 모의 보정 → 화면까지 1건 수신 및 선택을 확인했다. 기존 39개 발화가 나온 실제 사이트와 채팅 0건의 단일 원인은 확정할 수 없다. 실제 Twitch, YouTube 라이브와 다시보기의 변경된 DOM, 교차 출처 프레임, 다른 플랫폼은 추가 확인이 필요하다.

## 빌드 및 회귀 검사

2026-12-31 확장 0.5.4 기준으로 CTest 19개와 별도 자동 시작 테스트를 통과했다. `browser.chat_platforms`는 테스트 코드를 고친 뒤 통과했다. 아래는 0.4.0 당시 기록이다.

Release 빌드 후 CTest 16개가 모두 통과했다. 로컬 서버를 사용한 WinHTTP 시간 초과, 429 및 재요청 억제, 모의 OAuth 갱신, DPAPI, 로그 비식별화, 문맥 순서와 만료, 단어장 검증, 적체와 재시작, 32초 연속 음성, 설정 복원, 실제 Chromium 캡처와 Vulkan 추론을 포함한다. WinHTTP의 수신 시간 제한은 운영체제의 타이머 단위에 따라 늦게 발동할 수 있다. 브리지에는 별도의 AbortSignal을 적용한다.

설치 후 실행 파일, 브리지 두 파일, 웨일 등록 확장과 배포 확장의 코드 및 리소스 15개 해시가 일치했다. 두 review.json은 덮어쓰지 않았다. 배포 실행 파일과 웨일 등록 폴더를 별도 Chromium 프로필에서 열고 Kotoba 원문 자막이 영상 안에 나타나는 것을 확인했다. 기본 설정에서 재생 시작부터 첫 표시까지 6501ms였다. 이 측정은 발화 종료 지연과 다르다. 실제 웨일에서 이미 로드한 확장은 다시 로드해야 한다.

## 재현

```powershell
$env:OVERLAYTRANS_WHISPER_GPU = '0'
$m = 'core/models/ggml-kotoba-whisper-v2.0-q5_0.bin'
$w = 'build/issue77-ninja/japanese-speech.wav'
out/studio/cloud/speech_benchmark.exe $m $w
out/studio/cloud/live_replay.exe $m $w full
out/studio/cloud/live_replay.exe $m $w dynamic
$env:OVERLAYTRANS_AUDIO_MARGIN_MS = '2000'
out/studio/cloud/speech_benchmark.exe $m $w
python tests/speech/Fleurs.py out/studio/cloud/overlaytrans.exe $m --ffmpeg build/denoise-tools/ffmpeg-9.1-essentials_build/bin/ffmpeg.exe
```

동적 비교 후에는 해당 PowerShell 창을 닫거나 OVERLAYTRANS_AUDIO_MARGIN_MS를 0으로 돌린다. 로컬 측정 산출물은 out/opt-ja와 out/opt-util에 있고 모델과 평가 음원은 배포하지 않는다.

발화 분리 비교는 16kHz 모노 PCM16 원본(`.pcm`)과 YouTube srv3 자막으로 실행한다. 앞 숫자는 100ms 단위 무음, 뒤 숫자는 동적 문맥 여유(ms)이고 0은 전체 문맥이다.

```powershell
out/studio/cloud/segment_replay.exe $m 4:0,4:2000 clip.pcm > result.tsv
python tests/speech/SegmentScore.py captions result.tsv
out/studio/cloud/live_replay.exe core/models/ggml-large-v3-turbo-q5_0.bin clip.pcm align-full 1 cues.tsv
out/studio/cloud/live_replay.exe core/models/ggml-large-v3-turbo-q5_0.bin clip.pcm early-full 1 cues.tsv
python tests/network/LiveBenchmark.py (Resolve-Path out/studio/cloud/overlaytrans.exe) core/models/ggml-large-v3-turbo-q5_0.bin stt clip.wav --repeat 5 --restart --sample 60
```

## 0.4.0 작업에서 변경한 파일

- 루트 및 문서 — CMakeLists.txt, docs/live.md, docs/live-performance.md
- src/overlaytrans/audio — SpeechBuffer.cpp, SpeechBuffer.h
- src/overlaytrans/speech — Transcribe.cpp, Transcribe.h
- src/overlaytrans/network — LivePipeline.cpp, LivePipeline.h, SubtitleServer.cpp, SubtitleServer.h, extension/SubtitleClient.mjs
- src/overlaytrans/monitoring — CaptionLog.h, Latency.h
- src/overlaytrans/translation — Context.h, api/ApiTranslator.cpp, api/ApiTranslator.h, api/WinHttpTransport.cpp, api/WinHttpTransport.h, chatgpt/Plan.mjs, chatgpt/OAuth.mjs
- src/overlaytrans/chat — extension/Chat.js
- src/overlaytrans/command — main.cpp, LiveMenu.h, Start-Live.ps1, extension/Background.mjs, extension/Offscreen.mjs, extension/Popup.html, extension/Popup.mjs, extension/Viewer.mjs, extension/manifest.json
- tests — chat/BrowserSmoke.cjs, command/extension/ReviewMenu.cjs, command/extension/TabCapture.cjs, network/LivePipelineTests.cpp, network/LiveReplay.cpp, network/SubtitleServerHelper.cpp, network/SubtitleServerTests.py, speech/SpeechBenchmark.cpp, translation/ApiTranslationTests.cpp, translation/ChatGPTTests.mjs, translation/TransportTests.py
