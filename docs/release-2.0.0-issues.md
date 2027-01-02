# 이슈 #77~#80 정리

2027-01-01 기준 네 이슈는 모두 open이다. 작성 당시의 이전 구현이 아니라 현재 구현과 비교했다. 측정값은 [성능 보고서](live-performance.md)에 있다.

| 원격 이슈 | 현재 구현 | 남은 작업 |
| --- | --- | --- |
| [#77 일본어 방송·Radeon Vulkan AlignAtt 검증](https://github.com/higashiaka/Overlay-Trans/issues/77) | AlignAtt를 실험 옵션으로 새로 구현. RX 6600, Turbo, 전체 문맥으로 편집 영상 6개와 Twitch 3개에서 켬/끔 비교 완료. 원문은 빨리 보이지만 번역 지연 이득은 `flash_attn` 차이에서 나온 것이며 실험 옵션과 기본 꺼짐을 유지 | 정답이 있는 원본 방송의 정확도. 다른 GPU |
| [#78 딜레이 보정·사이트 캡처 안정성](https://github.com/higashiaka/Overlay-Trans/issues/78) | 0~10초 지연 재생 시청 창, YouTube·Twitch 자동 시작, 재연결 구현. 모의 페이지 자동 테스트 통과 | 실제 사이트와 Edge 확인, 1시간 이상 자원·지연·재연결 검증 |
| [#79 AlignAtt 반복 추론 최적화](https://github.com/higashiaka/Overlay-Trans/issues/79) | 최대 10초 구간을 약 1초마다 다시 인식. Whisper 모델은 재사용. GPU 사용률 평균 24% → 30%, 인식 대기 누적과 드롭 없음 | 현재 부하에서는 최적화가 필요하지 않음. 더 느린 GPU에서 대기가 쌓이면 재검토 |
| [#80 중간 출력 단어 경계](https://github.com/higashiaka/Overlay-Trans/issues/80) | 마지막 400ms 토큰 보류, 연속 두 번 일치한 앞부분만 누적. 안정된 문장의 DeepL 선요청 옵션 제공. 권장 설정에서 93개 발화 중 1개에서만 작동 | 선요청 조건을 넓힐지, 옵션을 없앨지 결정. 넓히면 번역 품질 비교 필요 |

남은 우선순위는 실제 방송의 안정성을 확인하는 #78이다. #77은 측정을 마쳤고 #79는 현재 필요하지 않다. #80의 선요청은 지금 조건으로는 효과가 없다.
