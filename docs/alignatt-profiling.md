# AlignAtt 비용 프로파일링

`OVERLAY_ALIGNATT_PROFILE` 환경 변수를 설정하면 attention 정렬에 성공한 중간 스냅샷마다 표준 오류에 encoder, Whisper decoder, attention 재생 시간을 밀리초로 출력한다. 마지막 값에는 재디코딩, 텐서 복사, 피크 계산이 들어간다. 이 값들은 녹화 재생 지연이나 전체 STT 시간과 별도다.

02:14–02:20 구간의 Vulkan smoke(오디오 컨텍스트 384)에서 1~5초 스냅샷 5개를 측정했다. encoder 중앙값은 108.3ms(105.9~114.9ms), decoder는 10.4ms(8.4~13.2ms), attention 재생은 5.9ms(4.2~6.5ms)였다. 이 구간에서 attention 재생만 줄이면 전체 처리 시간 개선 폭은 제한적이다. 오디오가 추가되면 양방향 encoder의 기존 프레임 표현과 decoder의 cross-attention 입력도 달라지므로, 접두부가 같다는 이유만으로 다음 스냅샷에 KV를 재사용할 수 없다. 조기 중단의 정확도와 비용은 별도 비교가 필요하다.

확정 접두부 뒤에 새 토큰이 없는 스냅샷은 attention 재생을 생략한다. 새 토큰이 있으면 기존 query 전체의 정규화는 유지하고 미확정 접미부에 대해서만 median filter와 피크 계산을 수행한다. 위와 같은 Vulkan smoke 한 번에서 attention 재생 중앙값은 5.90ms에서 5.86ms로 바뀌었으며, 중간 델타와 최종 출력은 동일했다. 이 표본으로 종단간 지연 개선 폭을 확정할 수 없다.
