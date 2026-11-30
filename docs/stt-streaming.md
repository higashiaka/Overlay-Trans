# AlignAtt 스트리밍 STT

`--stt-alignatt on`으로 실험 기능을 켠다. 기본값은 off다. Windows C++ 파이프라인에서 Whisper의 실제 cross-attention을 사용해, 들어온 음성으로 확정할 수 있는 토큰만 먼저 번역 파이프라인에 전달한다.

```powershell
./build/windows-x64/windows/Release/OverlayTransWin.exe --language ja --stt-alignatt on
```

## 동작

1. VAD가 발화 중 1초마다 누적 16kHz 모노 오디오 스냅샷을 보낸다. 인식 스레드가 바쁘면 아직 시작하지 않은 중간 스냅샷은 최신 것으로 합친다. 최종 구간은 버리지 않는다.
2. Whisper로 가설을 만든 뒤 해당 가설을 디코더에 다시 넣어 선택된 alignment head의 cross-attention을 추출한다. 패딩을 제외한 오디오 프레임을 대상으로 query 축 표준화, 시간 축 7프레임 median filter, head 평균을 적용한다.
3. 각 후보 토큰을 예측하는 query에서 attention이 최대인 프레임을 구한다. 끝 20프레임(400ms)을 참조하거나 정렬을 알 수 없는 첫 토큰부터 보류한다. 그 뒤에 안전한 토큰이 있어도 건너뛰어 출력하지 않는다.
4. 확정한 토큰 ID를 다음 스냅샷의 logits 필터로 고정한다. 같은 접두부를 다시 출력하지 않고 새로 확정한 텍스트만 전달한다. UTF-8 글자의 중간에서는 출력하지 않는다. 발화의 언어와 prompt는 첫 확정 이후 유지하며 언어 설정 변경은 다음 발화에 반영한다.
5. VAD 종료 또는 최대 버퍼 길이에서 나머지 가설을 확정한다. 새 구간 ID에서는 확정 상태를 초기화한다. 강제 분할은 이미 보낸 스냅샷보다 앞으로 되돌아가지 않아, 확정한 음성이 다음 구간에서 중복되지 않게 한다.

최대 버퍼 기본값은 6000ms다. `--stt-max-buffer-ms 3000`으로 더 짧게 실험할 수 있다. 일반 모드는 1000~30000ms, AlignAtt 모드는 단일 디코더 창을 유지하도록 1000~15000ms를 허용한다. VAD 32ms 창과 시작 여유 오디오가 추가될 수 있다. 강제 분할 뒤 250ms 미만인 꼬리도 기존 발화의 일부로 전달한다.

## 구현과 한계

- 근거: [AlignAtt 논문](https://arxiv.org/abs/2305.11408)의 attention 최대 위치 기반 접두부 확정 정책.
- 참고한 프로젝트: [Lightning-SimulWhisper](https://github.com/altalt-org/Lightning-SimulWhisper), 검토한 `simul_whisper/simul_whisper.py` blob `60a89fa806e3c97e29a972e5cff2ad4cecc7d711`.
- 원본의 [PolyForm Noncommercial 라이선스](https://github.com/altalt-org/Lightning-SimulWhisper/blob/main/LICENCE.txt) 코드를 복사하지 않은 독립 구현이다.
- Whisper의 tiny/base/small/medium, large-v3, large-v3-turbo 표준 차원은 내장 alignment-head preset을 사용한다. 차원만으로 구별할 수 없는 large-v1/v2 및 다른 파생 모델은 마지막 디코더 층의 head 전체를 사용한다. 파생 모델의 alignment 정확도는 별도 검증 대상이다.
- attention을 추출할 수 있도록 flash attention을 끈다. MLX/CoreML은 사용하지 않는다. upstream submodule 파일은 수정하지 않고, 프로젝트의 `whisper_alignatt.cpp`가 upstream 구현을 포함하는 방식으로 정적 라이브러리를 빌드한다. upstream 내부 구조에 의존하므로 submodule 갱신 시 빌드와 모델 검증이 필요하다.
- Lightning처럼 디코딩 도중 attention을 검사해 즉시 중단하는 최적화는 하지 않는다. 전체 가설을 만든 뒤 attention을 재계산하는 AlignAtt 방식이라 연산량이 늘 수 있다. 오디오가 늘면 encoder와 decoder를 다시 계산하며 KV cache를 스냅샷 사이에 재사용하지 않는다.
- CIF 단어 경계 감지는 포함하지 않는다. 토큰 확정은 단어 중간일 수 있다. 번역은 기존 구간 합치기 정책을 따른다. 이 기능은 발화 종료 전 출력을 가능하게 하지만 인식 정확도나 전체 자막 지연 개선을 보장하지 않는다.

## 검증

```powershell
cmake --preset windows-x64 -DOVERLAY_BUILD_VAD_TESTS=ON
cmake --build build/windows-x64 --config Release --target overlay_alignatt_policy_tests overlay_vad_tests overlay_recognition_stream_tests overlay_alignatt_smoke
ctest --test-dir build/windows-x64/core -C Release -R "overlay_(alignatt_policy|vad|recognition_stream)_tests" --output-on-failure
# 모델을 명시하는 수동 검증. 외부 번역 API를 호출하지 않는다.
./build/windows-x64/windows/Release/overlay_alignatt_smoke.exe MODEL.bin third_party/whisper.cpp/samples/jfk.mp3
```

정책 테스트는 끝 경계의 토큰 보류, 첫 불안정 토큰 이후 출력 금지, 확정 접두부 유지, final 해제, 패딩 제외, 균일/NaN attention 보류, 일본어·이모지 UTF-8 토큰 경계를 확인한다. VAD 테스트는 1/3/6초 상한, 임의 입력 청크, 최신 동률 경계, 짧은 꼬리 보존, 누적 스냅샷과 구간 ID, 강제 분할 시 스냅샷보다 앞에서 자르지 않는 것을 확인한다. 인식 대기열 테스트는 처리 중인 작업을 건드리지 않고 최신 대기 스냅샷으로 교체하는 것, final 보존과 타임스탬프·무음 간격 전달을 확인한다. 모델 smoke는 실제 cross-attention 경로에서 중간 출력, final 처리, 중복 출력 방지와 새 발화 초기화를 확인한다.

2026-11-28에 Windows x64 Release 빌드 및 CPU tiny.en-q5_1 + JFK MP3 검증을 수행했다. 1초 분량부터 `And`, 이후 `so my fellow`, `Americans` 등의 중간 출력이 나왔고 final 재호출 시 중복 출력 없이 종료했다. 이 기록의 초 단위 값은 입력 오디오 분량이며 실제 벽시계 지연 측정은 아니다. tiny의 오인식도 관찰되어 정확도 개선을 입증한 결과로 해석하면 안 된다.

같은 방송 녹화와 같은 모델로 AlignAtt off/on을 비교해야 한다. 첫 자막 시간, 최종 확정 시간, 인식 오류와 CPU/GPU 사용량을 따로 측정한다. 영어 tiny smoke만으로 일본어 방송이나 Radeon Vulkan에서의 정확도·실시간 성능을 판단할 수 없다.
