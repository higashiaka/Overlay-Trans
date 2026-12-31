# Chrome 웹 스토어 게시

워크플로 `.github/workflows/chrome-web-store.yml`이 확장만 빌드해 검사하고 ZIP을 만든다. 제출하면 심사를 통과해도 바로 공개되지 않고 대시보드에서 게시할 때까지 대기한다(`STAGED_PUBLISH`). `legacy/`의 배포 설정과는 관련이 없다.

## 처음 한 번

API로는 새 항목을 만들 수 없으므로 첫 ZIP은 직접 올린다.

1. [개발자 대시보드](https://chrome.google.com/webstore/devconsole)에서 **새 항목**을 누르고 ZIP을 올린다. ZIP은 워크플로 실행 결과의 `overlay-trans-extension`에서 받거나 아래 명령으로 만든다.
2. 아래 등록 자료로 스토어 등록정보, 개인정보 보호, 테스트 안내를 채운다.
3. 항목 ID 32자를 확인하고 저장소에 값을 등록한다. 게시자 ID와 OAuth 값은 같은 게시자 계정으로 만든 chzkCap의 값을 재사용할 수 있다. GitHub에서는 저장된 비밀 값을 다시 볼 수 없으므로 원본이 없으면 새로 발급한다.

```powershell
gh variable set CWS_PUBLISHER_ID -R higashiaka/Overlay-Trans
gh variable set CWS_ITEM_ID -R higashiaka/Overlay-Trans
gh secret set CWS_CLIENT_ID -R higashiaka/Overlay-Trans
gh secret set CWS_CLIENT_SECRET -R higashiaka/Overlay-Trans
gh secret set CWS_REFRESH_TOKEN -R higashiaka/Overlay-Trans
```

직접 만들 때는 로컬 `review.json`이 섞이지 않도록 새 폴더에 설치한 확장을 사용한다.

```powershell
cmake --install out/studio --component OverlayTrans --prefix out/store
node src/overlaytrans/command/extension/store/Check.mjs out/store/extension
Compress-Archive -Path out/store/extension/* -DestinationPath out/overlay-trans-extension.zip -Force
```

## 새 버전 제출

1. `manifest.json`의 버전을 올려 병합한다. 이미 올린 버전은 다시 쓸 수 없다.
2. 제출할 커밋에 버전과 같은 태그를 붙여 올린다. 태그를 올리면 바로 심사에 제출된다.

```powershell
git tag webstore-v2.0.0
git push origin webstore-v2.0.0
```

3. 심사 후 대시보드에서 게시한다. 승인 후 30일 안에 게시하지 않으면 초안으로 돌아간다.

워크플로가 기본 브랜치에 있으면 Actions 탭에서 직접 실행할 수도 있다. `submit_for_review`를 끄면 ZIP만 만든다. 제출은 `main` 또는 버전이 일치하는 태그에서만 가능하다.

## 등록 자료

**이름:** Overlay-Trans

**요약:** 매니페스트의 `description`을 사용한다.

**상세 설명**

> 일본어 방송을 한국어 자막과 함께 보세요. 재생 중인 탭의 소리를 내 PC에서 인식하고, 선택한 번역 서비스로 번역해 영상 위에 표시합니다.
>
> - 음성 인식은 PC의 Whisper로 실행합니다. 소리를 외부로 보내지 않습니다.
> - DeepL 초안을 먼저 보여 주고 LLM으로 다듬을 수 있습니다. DeepL, OpenAI, Claude, Gemini, OpenRouter, ChatGPT 구독 등을 지원합니다.
> - 번역 서비스 없이 원문 자막만 볼 수도 있습니다.
> - 자막 크기, 위치, 배경을 조절할 수 있고 전체 화면을 지원합니다.
>
> 필요한 것: Windows x64 PC, 무료 Overlay-Trans 앱, Node.js 22 이상, Whisper 모델 파일. 앱 없이 확장만으로는 동작하지 않습니다. 번역 서비스는 본인의 계정이나 API 키가 필요하고 요금이 발생할 수 있습니다. 보호된 콘텐츠에서는 동작하지 않을 수 있습니다.
>
> YouTube, Twitch, DeepL, OpenAI 등과 제휴하지 않은 독립 프로젝트입니다.

**카테고리:** 도구. **언어:** 한국어.

**단일 목적:** 사용자가 선택한 탭의 음성을 PC의 Overlay-Trans 앱에서 인식·번역해 그 탭에 자막으로 표시한다.

**개인정보처리방침 URL:** `https://github.com/higashiaka/Overlay-Trans/blob/dev/docs/privacy.md`

| 권한 | 사용 이유 |
|---|---|
| tabCapture | 사용자가 자막을 시작한 탭의 소리를 받는다 |
| offscreen | 서비스 워커에서 할 수 없는 소리 처리를 자막이 켜진 동안 유지한다 |
| activeTab, scripting | 사용자가 선택한 탭에 자막을 표시하고, 동의한 경우 방송 채팅을 읽는다 |
| storage | 자막 설정과 앱 연결 정보를 저장한다 |
| nativeMessaging | 사용자가 등록한 PC의 Overlay-Trans 앱에서 연결 정보를 받아 자동으로 재연결한다 |
| `http://127.0.0.1/*` | 같은 PC에서 실행 중인 Overlay-Trans 앱과 통신한다 |
| `https://www.youtube.com/*`, `https://www.twitch.tv/*` | 재생 시작을 감지해 등록한 사용자의 자막을 자동으로 켜고 플레이어 위치에 맞춘다 |

**원격 코드:** 사용하지 않는다. 모든 코드가 패키지에 들어 있다.

**데이터 사용 공개:** 웹사이트 콘텐츠(탭의 소리에서 인식한 문장, 동의한 경우 채팅과 방송 정보), 인증 정보(사용자가 입력한 API 키). 판매, 목적 외 사용, 신용 평가 사용은 모두 해당 없음.

**테스트 안내:** 앱 다운로드 주소와 버전, Whisper 모델 준비 방법, `Start-Live.cmd` 실행, 연결 코드 입력, **음성 인식만 · 원문**으로 시작하는 순서를 적는다. 이 방식은 API 키 없이 확인할 수 있다.

**이미지:** 아이콘은 패키지의 `icons/128.png`. 스크린샷은 1280×800 또는 640×400으로 1장 이상 필요하다. 다른 사람의 방송이나 채팅이 보이지 않게 촬영한다.

## 제출 전 확인

- 확장이 요구하는 버전의 Windows 앱을 먼저 공개한다. 공개된 1.5.0은 이전 구현이라 이 확장과 연결되지 않는다. 심사자가 앱을 받을 수 없으면 기능을 확인할 수 없다.
- 스토어에서 설치한 확장은 ID가 다르므로 사용자는 앱 연결 코드를 한 번 다시 등록해야 한다.
