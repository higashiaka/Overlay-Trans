# 이슈 #77~#80 정리

2026-12-31 기준 네 이슈는 모두 open이다. 작성 당시의 이전 구현이 아니라 현재 `dev` (`3b61a5b`)와 비교했다. 원격 이슈의 본문·상태·라벨·댓글은 변경하지 않았다.

| 원격 이슈 | 현재 구현 | 남은 작업 |
| --- | --- | --- |
| [#77 일본어 방송·Radeon Vulkan AlignAtt 검증](https://github.com/higashiaka/Overlay-Trans/issues/77) | AlignAtt를 실험 옵션으로 새로 구현. RX 6600 Vulkan에서 낭독 음성의 속도와 CER 측정 | 같은 방송 음성으로 AlignAtt 켬/끔의 정확도와 지연 비교, 누락·중복 확인 |
| [#78 딜레이 보정·사이트 캡처 안정성](https://github.com/higashiaka/Overlay-Trans/issues/78) | 0~10초 지연 재생 시청 창, YouTube·Twitch 자동 시작, 재연결 구현. 모의 페이지 자동 테스트 통과 | 실제 사이트와 Edge 확인, 1시간 이상 자원·지연·재연결 검증 |
| [#79 AlignAtt 반복 추론 최적화](https://github.com/higashiaka/Overlay-Trans/issues/79) | 최대 10초 구간을 약 1초마다 다시 인식. Whisper 모델은 재사용 | 반복 추론의 GPU 부하 측정 후 최적화 여부 결정 |
| [#80 중간 출력 단어 경계](https://github.com/higashiaka/Overlay-Trans/issues/80) | 마지막 400ms 토큰 보류, 연속 두 번 일치한 앞부분만 누적. 안정된 문장의 DeepL 선요청 옵션 제공 | 선요청이 지연, 번역 품질, 요청 수에 주는 영향 비교 |

우선순위는 자막 지연과 번역 품질에 직접 영향을 주는 #77과 #80, 그다음 안정성을 확인하는 #78이다. #79는 #77의 측정에서 GPU 부하가 문제로 확인되면 진행한다.
