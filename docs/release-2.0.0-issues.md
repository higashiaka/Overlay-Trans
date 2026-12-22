# 이슈 #77~#80 정리안

2026-12-22 원격 본문을 읽고 새 구현 `4c93071`과 비교했다. 네 이슈는 모두 open이며 기준은 이전 `dev 127222a`, PR #75/#76이다. 원격 이슈의 본문·상태·라벨·댓글은 변경하지 않았다. 아래는 후속 작업 분리 제안이다.

| 원격 이슈 | 새 구현에 필요한 요구 | 이전 구현에만 해당하거나 보류할 작업 | 제안 |
| --- | --- | --- | --- |
| [#77 일본어 방송·Radeon Vulkan AlignAtt 검증](https://github.com/higashiaka/Overlay-Trans/issues/77) | 동일 일본어 방송의 정확도, 첫/최종 지연 p50/p95, 누락·중복, CPU·메모리·대기열과 장시간 평가 | AlignAtt off/on 비교, Radeon Vulkan 권장 설정은 현재 구현에 해당하지 않음. 새 인식은 upstream Whisper CPU 배치 호출 | 새 스트리밍 경로의 CPU 기준선·일본어 품질 과제로 분리. GPU 평가는 CPU 측정 후 결정 |
| [#78 딜레이 보정·사이트 캡처 안정성](https://github.com/higashiaka/Overlay-Trans/issues/78) | Chrome/Edge·YouTube/Twitch/사용자 사이트의 캡처/표시, 버전·DRM 제한, 1시간 자원/지연, 탭/앱 종료·재연결, 이중 출력·중복 인식·세션 혼입·자원 해제 | 별도 시청 창, 보정 끄기/수동/자동, 10초 보정 상한, WASAPI 복귀는 새 코드에 없음 | 탭 캡처·자동 자막 호환성/수명 검증으로 분리. 재생 보정 기능은 후속 범위 |
| [#79 AlignAtt 반복 추론 최적화](https://github.com/higashiaka/Overlay-Trans/issues/79) | 실제 측정 기반 병목 제거, 확정 출력·UTF-8·final 보존, 누락·중복·상태 초기화 회귀 방지 | attention 재추출, 누적 스냅샷 KV cache, 디코딩 조기 중단은 이전 AlignAtt 구조의 최적화 | 먼저 새 인식·번역의 호출별 모델 로드를 지속 세션으로 개선하고 CPU 측정. AlignAtt 최적화의 직접 이식은 하지 않음 |
| [#80 중간 출력 단어 경계](https://github.com/higashiaka/Overlay-Trans/issues/80) | 중간 출력을 도입할 때 일본어/영어 번역 품질·경계 보류 지연 비교, 종료/강제 분할 시 잔여 출력 전달, 문자 손상·누락·중복 방지 | AlignAtt 토큰 확정·attention 경계와 CIF는 현재 없음 | 새 스트리밍의 확정 단위/번역 요청 단위 계약과 회귀 테스트로 분리. CIF 채택은 필수로 두지 않음 |

새 구현에는 `tabCapture`, AudioWorklet, WASAPI, AlignAtt, CIF, 재생 딜레이 보정이 없고, 오디오 업로드·연속 결과·세션 대기열도 없다. 이슈에 적힌 이전 자동 테스트나 CPU tiny.en 실측을 새 경로의 검증으로 승계하지 않는다.

새 과제 순서는 탭 입력/세션 계약 → 지속 인식·번역 및 확정/취소 계약 → 자동 표시 → CPU·품질·사이트·장시간 검증이다. 실제로 원격 이슈를 재분류하거나 새 이슈를 생성하는 작업은 이 변경에 포함하지 않는다.
