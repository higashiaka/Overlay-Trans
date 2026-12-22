# Overlay-Trans

실시간 음성 번역 오버레이를 제로베이스로 재구현하는 프로젝트입니다.

기존 구현은 `legacy/`에 보관합니다. 요구사항과 동작을 파악할 때만 참고하며, 기존 코드를 복사하거나 새 구현에서 import·링크·빌드하지 않습니다.

## 프로젝트 구조

[PocketMine-MP](https://github.com/PocketMine/PocketMine-MP/tree/master/src/pocketmine)의 기능별 소스 구성을 참고합니다. 언어와 프레임워크는 별도로 결정합니다.

```text
src/overlaytrans/
  audio/          # 오디오 입력, 캡처, 버퍼링
  speech/         # 음성 감지와 음성 인식
  translation/    # 번역 요청, 제공자 연동
  subtitle/       # 자막 상태, 타이밍, 표시
  network/        # 앱과 클라이언트 간 통신
  config/         # 설정 로딩과 검증
  command/        # 실행 명령과 옵션
tests/            # src의 기능별 구성을 따라 작성
docs/             # 새 구현의 설계와 사용 문서
legacy/           # 기존 소스, 의존성, 빌드·배포 설정
```

각 기능의 인터페이스와 구현은 해당 기능 폴더에 함께 둡니다. 소스와 헤더를 별도 최상위 트리로 나누지 않습니다. 플랫폼·제공자별 하위 폴더는 실제 구현이 필요할 때 추가합니다. 실행 진입점은 기능들을 연결하는 역할만 담당합니다.

기술 구성은 C++ Windows 네이티브 앱 + JavaScript 브라우저 확장, CMake를 유지합니다.

16kHz 모노 PCM16 WAV 검사(`inspect-wav`), Whisper CPU 음성 인식(`transcribe`), GGUF 모델 CPU 번역(`translate`), 이중 언어 SRT 생성(`subtitle`), 인증된 로컬 HTTP 자막 전달(`serve`)을 구현했습니다. 브라우저 표시는 이후 단계입니다. [구현 순서와 빌드 방법](docs/reimplementation.md)을 참고하세요.
