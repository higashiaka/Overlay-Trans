# Overlay-Trans

Windows C++20 서버와 Chrome MV3 확장으로 방송 탭의 음성을 번역합니다. 음성 인식은 PC에서 Whisper로 실행하고 번역은 외부 API를 사용합니다. 외부 API를 적극적으로 활용해 자막 지연을 줄이고 번역 품질을 높이는 것이 목표입니다. Node.js 22 이상과 Whisper 모델을 준비하고 Start-Live.cmd를 실행합니다. 확장에서 본인의 API를 연결해 DeepL 단독, LLM 단독 또는 DeepL 초안과 LLM 보정을 선택할 수 있습니다. 자막은 기본적으로 방송 영상 안에 표시합니다.

- [실시간 자막 실행 및 개인정보 안내](docs/live.md)
- [빌드, 파일 입력 및 SRT 내보내기](docs/reimplementation.md)
- [성능 보고서](docs/live-performance.md)
- [구현 단계별 검증 기록](docs/validation-live.md)
- [2.0.0 출시 기준](docs/release-2.0.0.md)
- [전체 문서 목록](docs/README.md)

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
  chat/           # Twitch 및 YouTube 채팅 수집
  monitoring/     # 최근 지연 통계
  config/         # 설정 로딩과 검증
  command/        # 실행 명령과 옵션
tests/            # src의 기능별 구성을 따라 작성
docs/             # 새 구현의 설계와 사용 문서
legacy/           # 기존 소스, 의존성, 빌드·배포 설정
```

각 기능의 인터페이스와 구현은 해당 기능 폴더에 함께 둡니다. 소스와 헤더를 별도 최상위 트리로 나누지 않습니다. 플랫폼·제공자별 하위 폴더는 실제 구현이 필요할 때 추가합니다. 실행 진입점은 기능들을 연결하는 역할만 담당합니다.

기술 구성은 C++ Windows 네이티브 앱 + JavaScript 브라우저 확장, CMake를 유지합니다.

WAV 파일에서 자막을 만들거나, Chrome 탭의 오디오를 로컬 서버로 전송해 번역 자막을 표시할 수 있습니다. [빌드와 실행 방법](docs/reimplementation.md)을 참고하세요.
