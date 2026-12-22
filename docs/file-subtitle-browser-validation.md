# 파일 기반 자막 브라우저 검증

2026-12-22 KST. 기준은 fetch한 최신 `origin/dev`의 `46899ac2bf959b9ad0dd7f92a10c8772463106a2`와 [2.0.0 계획](release-2.0.0.md)이다. 작업 브랜치는 `verify/file-subtitle-browser`이며 수정과 검증 기록은 로컬 커밋으로 보관한다. 푸시·PR 생성·병합은 하지 않았다.

**판정: 부분 검증. Chrome·Edge 사용자 흐름의 실제 화면 검증은 완료하지 못했다.** 아래 자동 테스트 통과를 브라우저 E2E 통과로 해석하지 않는다. 2.0.0의 실시간 입력·자동 자막 완료 조건도 충족하지 않는다.

## 실행 환경과 실제 브라우저 시도

- Windows 10 x64, Node v24.18.0. 기존 ASCII 정션 `C:/Temp/overlaytrans-release-4c93071-workspace`가 현재 작업 트리를 가리키는 환경에서 기존 Release 빌드를 사용했다.
- Chrome `159.0.8154.108`: HKCU App Paths에서 `%LOCALAPPDATA%/Google/Chrome/Application/chrome.exe`를 확인했다. PATH나 Program Files만 확인해서 미설치라고 판단하지 않았다.
- Edge `159.0.4402.72`: `C:/Program Files (x86)/Microsoft/Edge/Application/msedge.exe`.
- 전용 GUI/브라우저 제어 도구와 로컬 Playwright·Puppeteer·Selenium 패키지는 없었다. 두 브라우저를 별도 `out/browser-validation/*-profile`로 headless 실행하고 CDP `/json/version`, `/json/list`에 실제 연결했다. 기존 사용자 프로필로 실행하지 않았다.
- `--load-extension`에 CMake로 조립한 확장 경로를 전달했다. Chrome에서는 해당 확장 워커가 확인되지 않았다. Edge에서는 `/background.mjs` 워커가 한 차례 확인됐지만 후속 CDP 확장 팝업 탭에서 `chrome.runtime.getManifest()`가 `TypeError`로 실패했다. 확장 설치·팝업 연결 성공으로 판정하지 않았다. 원인은 확정하지 않았다.
- 툴바 클릭, activeTab 권한 부여, 팝업 제출, 화면 표시를 실제 사용자 흐름으로 조작하지 못했다. 제품 코드를 일반 페이지에 직접 주입하거나 권한을 우회해서 통과로 처리하지 않았다.
- 탐색 증거는 Git 제외 경로 `out/browser-validation/probe-19222.json`, `probe-19223.json`에 있다. 실패한 CDP 탐색 스크립트 `probe.mjs`는 검증용 테스트로 등록하지 않았다. 시도한 브라우저는 CDP `Browser.close`로 닫았고 `serve` 자식 프로세스도 종료했다.

## 현재 지원 범위

| 동작 | 구현 기준 동작 | 실제 Chrome / Edge |
| --- | --- | --- |
| 확장 설치 | 빌드의 `extension/`을 압축 해제 로드, MV3, 버전 0.1.0 | 양쪽 설치 UI 미검증; Edge 워커 관측만 부분 확인 |
| serve 연결 | 최대 30초 16kHz 모노 PCM16 WAV를 인식·번역한 후 루프백 서버 시작; 매 실행 새 토큰 | 브라우저 연결 미검증; 실제 모델→serve→HTTP는 통과 |
| 원문·번역문 표시 | 일반 HTTP(S) 페이지에서 버튼으로 한 번 조회, 아래쪽 이중 언어 텍스트 | 양쪽 화면·글꼴·배치 미검증 |
| 반복 표시 | 같은 문서에 리스너 하나, 기존 자막을 새 자막 하나로 교체 | 양쪽 미검증; 가짜 DOM/API 단위 테스트만 통과 |
| 숨기기 | 서버 요청 없이 현재 문서의 자막 제거; 처음 누르면 스크립트 설치 | 양쪽 미검증; API/DOM 단위 테스트만 통과 |
| 페이지 이동 | 새 문서에는 다시 표시 필요; 조회 중 이동하면 이전 요청은 새 문서에 전달하지 않음 | 양쪽 미검증; 문서 ID 회귀 테스트만 통과 |
| 잘못된 포트 | 1~65535 정수 검사; 닫힌 포트·연결 실패는 연결 오류 | 양쪽 팝업 미검증; 클라이언트 및 실제 서버 종료 후 연결 실패 통과 |
| 잘못된 토큰 | 소문자 16진수 32자리 형식 검사; 형식은 맞으나 불일치하면 401 오류 | 양쪽 팝업 미검증; 실제 네이티브 401 및 클라이언트 오류 통과 |
| 서버 종료 | 다음 표시 요청 시 연결 오류; 숨기기는 계속 가능; 기존 표시를 자동 제거하지 않음 | 양쪽 UI 미검증; 실제 서버 종료 후 클라이언트 오류 통과 |

자막은 `duration_ms` 경과로 사라지지 않는다. 실패한 표시 요청도 기존 자막을 지우지 않는다. 팝업을 다시 열면 포트는 기본값 8765, 토큰은 다시 입력해야 한다. 탭 전환은 이전 탭 자막을 자동 제거하지 않는다. SPA의 같은 문서 내 URL 변경도 정리 대상이 아니다. 뒤로/앞으로 이동 시 BFCache 복원 여부와 자막 잔존은 실제 브라우저 미검증이다.

자동 폴링·서버 종료 감지·재연결·동영상 시간 동기화·자동 숨김·탭 오디오 캡처·실시간 PCM/인식/번역·세션 수명 관리·전체 화면 대응은 미구현이다. 이를 파일 미리보기의 결함과 혼동하지 않는다. 전체 화면이나 사이트별 레이아웃 호환성은 검증하지 않았다.

## 발견한 결함과 수정

기존 `Background.mjs`는 활성 탭 ID를 얻고 fetch가 끝난 뒤 그 탭에 스크립트를 주입했다. 탭 ID는 탐색 후에도 같으므로, 같은 출처의 다른 문서로 이동했을 때 이전 요청의 자막이 새 페이지에 나타날 수 있었다. 이는 실제 화면에서 관측한 결함이 아니라 코드 검토 및 모의 API로 재현한 경쟁 조건이다.

스크립트를 조회 전에 주입하고 반환된 `documentId`를 보관하여 show/hide 메시지의 대상으로 지정했다. 문서가 사라졌으면 성공 응답을 보내지 않는다. 다른 탭을 선택해도 처음 선택했던 탭과 문서를 대상으로 유지한다. 자동 탐색 감지나 SPA 세션 관리를 추가한 것은 아니다.

`tests/command/extension/BackgroundTests.mjs`에서 문서 A의 요청이 진행 중일 때 B로 교체되는 상황을 만들고, B에 메시지를 전달하지 않으며 실패 응답을 반환하는지 검사한다. 일반 표시·숨기기에도 문서 대상 옵션을 검증한다. `tests/network/extension/SubtitleClientTests.mjs`는 실제 helper의 잘못된 토큰과 프로세스 종료 후 연결 실패를 추가 검증한다. 새 코드는 기능별 `src/overlaytrans/`에, 테스트는 대응하는 `tests/`에 두었다. legacy 코드·의존성·배포 설정은 연결하지 않았다.

조립 출력의 워커만 원래 dev 버전으로 잠시 바꿔 회귀 테스트가 실패하는 것도 확인했다(`ok: true`가 반환되어 실패). 이후 CMake target으로 수정 버전을 복원하고 전체 검증을 통과했다. 이 비교 과정에서 모의 API의 기본 전송을 실제처럼 현재 문서로 전달하도록 보완했다. 서버 종료 회귀 테스트를 추가하면서 종료 신호로 이미 끝난 helper를 finally에서 다시 기다려 발생한 5초 timeout도 발견하여, `signalCode`를 함께 확인하도록 테스트 정리 코드를 수정했다.

## 실행한 검증

기존 빌드의 `overlaytrans_extension` target을 다시 실행하여 수정된 확장을 조립했다. C++ 소스 변경은 없다.

```powershell
Set-Location C:/Temp/overlaytrans-release-4c93071-workspace
$cmake = 'C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
& $cmake --build out/release-2.0.0/post-reboot-ascii --config Release --target overlaytrans_extension
$env:OVERLAYTRANS_EXTENSION_DIR = "$PWD/out/release-2.0.0/post-reboot-ascii/extension"
$env:OVERLAYTRANS_SERVER_HELPER = "$PWD/out/release-2.0.0/post-reboot-ascii/Release/subtitle_server_helper.exe"
node --test tests/network/extension/SubtitleClientTests.mjs tests/subtitle/extension/OverlayTests.cjs tests/command/extension/BackgroundTests.mjs
& (Join-Path (Split-Path $cmake) 'ctest.exe') --test-dir out/release-2.0.0/post-reboot-ascii -C Release --output-on-failure
```

결과: 확장 Node 테스트 **9/9, 실패 0, skip 0**. 전체 CTest **9/9**, 실제 모델 integration 3개 포함. CTest의 `browser.extension`은 Node 테스트 묶음의 이름이며 실제 브라우저 실행을 뜻하지 않는다. 최초 Node 실행은 helper 파일명을 잘못 지정하여 ENOENT로 1개 실패했고, 실제 `subtitle_server_helper.exe` 경로로 수정한 뒤 재실행했다. 제품 결함으로 분류하지 않았다.

최종 로그는 Git 제외 경로 `out/browser-validation/extension-tests.log`, `ctest.log`, `ctest.xml`이며, 수정 전 회귀 실패 로그는 `regression-before.log`다. 최종 CTest는 4.25초에 9개 모두 통과했고 JUnit에서도 skip 0이다. `git diff --check`도 통과했다.

실제 `serve`도 별도로 실행했다. Whisper tiny.en과 Qwen2.5 0.5B Q4_K_M, upstream JFK 앞 3초 WAV, 입력 언어 `en`, 대상 `Korean`, 포트 `0`을 사용했다. stdout으로 받은 포트·토큰으로 HTTP 조회하여 다음 결과를 확인했다.

```json
{"version":1,"source":"And so am I fellow Americans.","translation":"나는 미국인입니다.","duration_ms":3000}
```

이는 브라우저 연결 및 인식·번역 품질 판정이 아니다. 해당 모델 해시·준비 방법은 [기존 검증 기록](release-2.0.0-validation.md)에 있다. 토큰은 문서에 저장하지 않았다.

## 필요한 수동 검증

아래를 Chrome와 Edge에서 각각 수행하고 결과를 별도로 기록해야 한다. 한쪽 성공을 다른 쪽으로 전용하지 않는다. 현재 모든 UI 항목의 결과는 **미검증**이다.

준비:

1. 위 명령으로 수정된 확장을 조립한다. 처음 빌드하는 환경은 [빌드 안내](reimplementation.md)와 [ASCII 경로 주의사항](release-2.0.0-validation.md)을 따른다.
2. 브라우저 버전, OS, 기준 SHA와 수정 여부, 확장 ID, 빌드 경로를 기록한다. Chrome은 `chrome://extensions`, Edge는 `edge://extensions`에서 개발자 모드를 켜고 `out/release-2.0.0/post-reboot-ascii/extension`을 압축 해제 로드한다. 소스 폴더를 로드하지 않는다. 확장 오류와 서비스 워커 콘솔을 확인한다.
3. 일반 HTTP(S) 테스트 페이지 A/B를 준비한다. 같은 출처의 서로 다른 문서와 다른 출처 페이지를 모두 사용한다. 예를 들어 `out/browser-validation/site/a.html`, `b.html`을 만들고 별도 터미널에서 `python -m http.server 18080 --bind 127.0.0.1 --directory out/browser-validation/site`로 제공한다. 주소는 `http://127.0.0.1:18080/a.html`, `/b.html`이다. 브라우저 내부 페이지와 확장 스토어는 표시 대상에서 제외한다.
4. upstream JFK를 다음처럼 3초로 잘라 테스트 WAV를 만든다. 모델은 기존 검증 기록의 파일을 사용한다.

```powershell
python -c "import wave; s=wave.open('out/release-2.0.0/post-reboot-ascii/_deps/whisper-src/samples/jfk.wav','rb'); t=wave.open('out/browser-validation/input.wav','wb'); t.setparams(s.getparams()); t.writeframes(s.readframes(48000)); t.close(); s.close()"
./out/release-2.0.0/post-reboot-ascii/Release/overlaytrans.exe serve out/release-2.0.0/models/ggml-tiny.en-q5_1.bin out/release-2.0.0/models/qwen2.5-0.5b-instruct-q4_k_m.gguf out/browser-validation/input.wav en Korean 8765
```

8765가 사용 중이면 다른 빈 포트 또는 `0`을 지정하고 실제 출력 포트를 입력한다. 서버 시작 전에 인식·번역이 수행되므로 `port=... token=...` 출력까지 기다린다.

| 순서 | 실제 조작 | 기대 결과와 남길 증거 |
| --- | --- | --- |
| 1 설치 | 각 확장 관리 UI에서 로드 후 툴바의 확장을 클릭 | 팝업 정상 열림, 권한/콘솔 오류 없음; 확장 목록과 팝업 캡처 |
| 2 연결·표시 | 페이지 A에서 출력 포트·토큰 입력 후 자막 표시 | 서버 JSON의 원문·번역문이 함께 보임, 성공 상태; 화면과 텍스트 대조, 토큰 마스킹 |
| 3 반복 | 같은 팝업에서 표시 3회; 닫고 다시 열어 입력 후 재표시 | 화면 자막 하나만 존재, 텍스트 중복 없음, 클릭마다 성공; 전후 캡처 |
| 4 수명·숨김 | 녹음 길이 3초보다 오래 기다린 뒤 숨기기 2회; 새 페이지에서도 숨기기 | 대기 중 유지, 숨기면 제거, 반복 숨김도 성공; 서버 접속 불필요 |
| 5 이동 | A에 표시 후 B로 전체 문서 이동·새로고침·다른 출처 이동; 각각 다시 표시 | 새 문서에 이전 자막 없음, 버튼을 누르면 다시 표시; 이전 문서/새 문서 캡처 |
| 6 조회 중 이동 | 서비스 워커 DevTools에서 5초 미만 지연을 주고 표시 직후 A→B 이동; 지연 해제 후 재표시 | A의 늦은 응답이 B에 나타나지 않음; 원래 요청 실패 상태/콘솔과 B 캡처. 새 요청은 성공 |
| 7 탐색 변형 | 뒤로/앞으로 이동, 탭 전환, SPA의 pushState 이동 | BFCache 자막 복원 여부와 같은 문서 자막 유지 여부를 관측 기록. 새 문서와 구분 |
| 8 포트 | 0·65536·소수 입력 후 제출; 정상 범위의 미사용 포트도 제출 | 잘못된 숫자는 HTML 폼 또는 클라이언트에서 거절, 미사용 포트는 연결 오류. 성공 문구 없음 |
| 9 토큰 | 빈 값·형식 오류·다른 32자리 소문자 hex를 입력 | 빈 값은 required, 형식 오류는 토큰 입력 안내, 유효 형식 불일치는 인증 오류; 정상 토큰으로 재시도 성공 |
| 10 종료 | 자막 표시 후 serve 터미널에서 Ctrl+C; 다시 표시 후 숨기기 | 기존 자막은 남음, 표시 요청은 연결 오류, 숨기기는 성공. 자동 종료 감지 문구를 기대하지 않음 |
| 11 재시작 | serve 재시작 후 이전 토큰·새 토큰으로 각각 제출 | 이전 토큰 실패, 새 토큰 성공; 포트도 실제 출력값 확인 |

서버 종료·잘못된 입력 후 기존 자막이 유지되는 것은 현재 수동 미리보기 동작이다. 실제 UI가 성공을 잘못 보고하거나 새 문서에 과거 응답이 나타나면 결함으로 기록한다. 검증 중 새로 확인되는 오류는 브라우저·단계·재현 순서·기대/실제 결과·콘솔 오류와 함께 추가한다. 완료 후 테스트용 서버만 종료하고 프로필·확장 제거 여부를 기록한다.

## 남은 판정

Chrome·Edge 설치 UI, serve 팝업 연결, 화면 원문·번역문, 반복 표시, 숨기기, 페이지 이동, 포트·토큰 오류 문구, 서버 종료·재시작의 실제 UI 동작이 모두 미검증이다. 전체 화면·사이트 호환성·1시간 안정성·CPU 지연·일본어 품질도 미검증 상태를 유지한다. [dev 대상 PR 초안](file-subtitle-browser-pr.md)은 이 제한을 포함한다.
