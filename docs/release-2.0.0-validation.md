# 2.0.0 준비 검증 기록

후속 파일 기반 자막 검증은 [브라우저 검증 기록](file-subtitle-browser-validation.md)에 별도로 기록했다. 최신 dev `46899ac` 기준의 부분 검증이며 Chrome·Edge 실제 사용자 흐름은 미검증 상태다. 아래 기존 기준선 검증 이력과 구분한다.

기록일: 2026-12-22 (Asia/Seoul). 검사 대상 `4c93071d5d7ec0dc8072b7005f38c24031530c3f`, 브랜치 `prep/2.0.0-release`.

**최신 판정:** 재부팅 후 ASCII 작업 경로에서 전 기능 ON Windows x64 Release 통합 빌드와 CTest **9/9**를 통과했다. 실제 모델 통합 3개 및 네이티브 서버를 포함한 확장 내부 테스트 **8/8, skip 0**을 확인했다. 아래 최초·재부팅 전 차단 기록은 이력이며, 최신 근거와 재현 절차는 「재부팅 후 재검증」에 있다. 실제 브라우저·실시간 처리·CPU 성능은 계속 미검증이다.

## 저장소와 환경

시작 시 `dev...origin/dev`이며 추적·미추적 사용자 변경은 없었다. `git fetch origin dev` 성공 후 `git rev-list --left-right --count dev...origin/dev`는 `0 0`이었다. 따라서 dev를 갱신하지 않고 독립 브랜치를 만들었다. 기존 파일과 로컬 자료를 삭제하거나 stash하지 않았다.

Windows 10 Education 10.0.19045 x64, Intel Core i7-9700 8코어/8논리 CPU, Node.js v24.18.0, Python 3.11.9 환경이다. PATH에서 CMake·CTest·MSVC `cl`·Ninja·clang++를 발견하지 못했다. 일반 CMake/Visual Studio 설치 경로와 Python cmake 패키지도 확인되지 않았다. 저장소 및 확인한 사용자 Hugging Face 캐시·Downloads·`.local`에서 실제 테스트용 Whisper/GGUF 모델을 발견하지 못했다. 시스템 전체에 모델이나 도구가 없다고 단정하지 않는다.

## 최초 실행 결과 (보완 전)

| 항목 | 결과 | 근거·제한 |
| --- | --- | --- |
| 원격 dev·로컬 변경 | 확인 완료 | fetch 성공, ahead/behind 0/0, 시작 작업 트리 깨끗함 |
| Windows x64 전체 구성 | 차단·미검증 | `cmake -S . -B out/release-2.0.0/native -G "Visual Studio 17 2022" -A x64` 실행 시 CommandNotFoundException, 종료 코드 1 |
| 네이티브 통합 빌드·CTest | 미검증 | 구성 불가로 실행하지 못함. 기능 OFF 빌드를 전체 통합 통과로 대체하지 않음 |
| 확장 Node 테스트 | 8개 중 7개 통과, 0 실패, 1 skip | 아래 명령. mock Chrome API·DOM 및 응답 검증 |
| Node→네이티브 서버 | 미검증(skip) | `OVERLAYTRANS_SERVER_HELPER` 실행 파일 없음 |
| 실제 인식·번역·SRT 통합 | 미검증 | 네이티브 실행 파일·검증 모델 없음 |
| 실제 탭 오디오→자동 자막 | 미구현·미검증 | 캡처·스트리밍·자동 갱신 경로가 아직 없음 |
| Chrome/Edge 설치·화면·사이트·전체 화면 | 미검증 | Node 테스트는 실제 브라우저를 실행하지 않음 |
| CPU 추론·지연·품질·1시간 안정성 | 미측정 | 모델/실행 환경을 준비한 뒤 수행 |
| GPU 필요 여부 | 미결정 | CPU 기준선 이후 결정 |

확장 파일은 `command/extension/CMakeLists.txt`와 같은 7개 소스/출력 매핑으로 `out/release-2.0.0/extension/`에 PowerShell Copy-Item으로 조립했다. CMake target 자체를 검증한 결과는 아니다. `out/`는 Git 제외 경로다.

```powershell
$env:OVERLAYTRANS_EXTENSION_DIR = "$PWD/out/release-2.0.0/extension"
node --test tests/network/extension/SubtitleClientTests.mjs tests/subtitle/extension/OverlayTests.cjs tests/command/extension/BackgroundTests.mjs
Remove-Item Env:OVERLAYTRANS_EXTENSION_DIR
```

통과 항목은 팝업 표시/숨김, 페이지 스크립트 요청 거절, 루프백 인증 요청, 잘못된 연결 입력 거절, 연결/인증 오류, 잘못된 응답 거절, DOM의 텍스트 표시·교체·숨김·중복 설치 방지다. skip은 `reads a cue from the native authenticated server`다. 명령 종료 코드 0은 skip까지 통과했다는 의미가 아니다.

`reimplementation.md`의 2026-12-08 실모델 결과는 이전 기록으로 보존한다. 이번 환경에서 재실행한 결과나 실시간 성능의 근거로 사용하지 않는다.

## 검증 보완: 설치 조사와 환경 준비

같은 브랜치의 기존 변경 및 출시 문서 4개를 먼저 읽었다. 기존 문서 사본은 Git 제외 경로 `out/release-2.0.0/documents-before-followup/`에 보존했다. 이 절 이후의 결과는 위 최초 기록과 구분한다. 사용자는 후속 지시로 필요한 도구 설치와 모델 다운로드를 승인했다.

PATH뿐 아니라 설치 프로그램 레지스트리(HKLM 64/32비트 및 HKCU), Visual Studio Setup/SDK 레지스트리, ProgramData의 Visual Studio 인스턴스, Program Files 두 경로, 사용자 프로필, `C:/usr`, `C:/Temp`, 접근 가능한 `D:/`에서 도구를 조사했다. CMake·CTest·MSVC·vswhere·개발자 환경 배치를 발견하지 못했다. NVIDIA의 Visual Studio Integration/Nsight와 VS Code 등록은 있었으나 C++ 컴파일러 설치 근거는 아니었다. `E:/`는 접근 불가였다. 조사에서 확인한 범위에서는 PATH 누락만의 문제가 아니라 필수 빌드 도구가 설치되지 않은 상태였다.

Microsoft 공식 [VS 2022 Build Tools 설치 프로그램](https://aka.ms/vs/17/release/vs_buildtools.exe)을 `out/release-2.0.0/tools/`에 받았고 Authenticode `Valid`, 서명자 Microsoft Corporation을 확인한 후 실행했다. 재현 가능한 설치 인수는 다음과 같다. `--norestart`를 사용하며 자동 재부팅하지 않는다.

```powershell
Start-Process -FilePath ./out/release-2.0.0/tools/vs_buildtools.exe -ArgumentList '--quiet --wait --norestart --nocache --add Microsoft.VisualStudio.Workload.VCTools --add Microsoft.VisualStudio.Component.VC.Tools.x86.x64 --add Microsoft.VisualStudio.Component.VC.CMake.Project --add Microsoft.VisualStudio.Component.Windows11SDK.26100' -WindowStyle Hidden -Wait
```

구성 요소는 C++ Build Tools workload, MSVC v143 x64/x86, C++ CMake 도구, Windows SDK 26100이다. ID는 [Microsoft 공식 구성 요소 목록](https://learn.microsoft.com/en-us/visualstudio/install/workload-component-id-vs-build-tools?view=vs-2022)을 확인했다. 설치 후에는 `vswhere -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`와 설치에 포함된 CMake 절대 경로로 검증한다. 기존 legacy 설정·캐시·배포 작업은 사용하지 않는다.

로컬 모델 검색에서도 Whisper/GGUF를 발견하지 못해 승인 후 아래 테스트 모델만 `out/release-2.0.0/models/`에 다운로드했다. 전체 시스템에 모델이 없다고 단정하지 않는다. 모델은 Git 추적 대상이 아니다.

| 모델 | 출처·라이선스 | 기대 SHA256 |
| --- | --- | --- |
| `ggml-tiny.en-q5_1.bin` | [ggerganov/whisper.cpp](https://huggingface.co/ggerganov/whisper.cpp/blob/main/ggml-tiny.en-q5_1.bin), MIT | `c77c5766f1cef09b6b7d47f21b546cbddd4157886b3b5d6d4f709e91e66c7c2b` |
| `qwen2.5-0.5b-instruct-q4_k_m.gguf` | [Qwen 공식 GGUF](https://huggingface.co/Qwen/Qwen2.5-0.5B-Instruct-GGUF/blob/main/qwen2.5-0.5b-instruct-q4_k_m.gguf), Apache-2.0 | `74a4da8c9fdbcd15bd1f6d01d621410d31c6fc00986f5eb687824e7b93d7a9db` |

Whisper는 32,166,155바이트, Qwen은 491,400,032바이트이며 두 파일 모두 위 공식 SHA256과 일치했다. Qwen 첫 다운로드는 curl 오류 56(Schannel 전송 중단)으로 불완전했으며 해시 불일치를 확인하여 테스트에 사용하지 않았다. `curl -C -`로 이어받아 종료 코드 0과 전체 파일 해시 일치를 확인했다. 연결 smoke 결과를 일본어 정확도나 실시간 CPU 성능으로 해석하지 않는다.

### 설치 완료와 CMake 차단 원인 조사

- VS 2022 Build Tools 17.14.47 (`17.14.38010.16`) 설치를 마쳤다. 설치 프로그램 종료 코드는 `3010`(설치 성공·재부팅 필요)이었다. 재부팅은 수행하지 않았다. 설치 직후 vswhere의 `isComplete=true`, `isLaunchable=true`, `isRebootRequired=false`도 확인했다. 두 정보가 다르므로 재부팅 필요 상태가 완전히 해소됐다고 간주하지 않는다.
- MSVC `19.44.35230.0`, 도구 폴더 `14.44.35207`, Windows SDK `10.0.26100.0`, CMake `3.31.6-msvc6`, Ninja `1.12.1`을 확인했다. CMake의 `--version`과 간단한 자식 프로세스 실행은 성공했다. 전역 PATH를 수정하지 않고 절대 경로/개발자 환경을 사용했다.
- 음성 인식·번역·서버·테스트를 모두 ON으로 두고 두 모델의 실제 절대 경로를 지정하여 `out/release-2.0.0/native/`에 VS x64 구성을 시도했다. MSVC C/C++ 식별까지 성공한 뒤 CMake가 `-1073740791` (`0xC0000409`)로 비정상 종료했다. 정상적인 configure/generate 완료가 아니며 통합 빌드 성공으로 볼 수 없다.
- `VSLANG=1033`의 새 `native-en/`, Kitware 공식 CMake `3.31.6`의 새 `native-upstream/`, 개발자 환경의 Ninja 구성도 비정상 종료했다. VS 빌드와 Ninja 생성기 모두 성공하지 못했다.
- 추가 CMake는 [Kitware 공식 v3.31.6 배포물](https://github.com/Kitware/CMake/releases/tag/v3.31.6)의 Windows x64 ZIP이며 [공식 SHA256 목록](https://github.com/Kitware/CMake/releases/download/v3.31.6/cmake-3.31.6-SHA-256.txt)과 `d163cd3ab4959b0a53fa8988f2ddbd2e6c501658201e6a154386bad9dbe4f836` 일치를 확인했다. `out/release-2.0.0/tools/`에만 풀었으며 시스템에 별도 CMake를 중복 설치하지 않았다. 압축 해제 완료 전 실행한 1회는 `CMAKE_ROOT` 부재로 종료 코드 1이었고, 해제 완료 후의 정상 배치에서도 원래 비정상 종료가 재현됐다.
- `C:/Temp/overlaytrans-toolchain-probe-4c93071/`에 `cmake_minimum_required`와 `project(... LANGUAGES C CXX)`만 둔 최소 프로젝트를 만들어 재현했다. ASCII 소스·빌드 경로의 VS 생성기, VsDevCmd를 직접 호출한 Ninja, 명시적 linker/lib/mt 경로에서도 같은 비정상 종료였다. 사용자 프로젝트 코드와 한글 저장소 경로만으로 발생하는 오류라는 근거는 없다.
- trace에는 컴파일러 식별·도구 탐색 단계까지 기록됐고, 프로젝트 기능의 컴파일 단계에는 진입하지 못했다. 정확한 CMake 충돌 원인은 미확정이다. 설치의 재부팅 요청과 충돌의 인과관계도 아직 입증되지 않았다. 다음 조치는 작업을 저장한 뒤 재부팅하고 최소 프로젝트와 전체 구성을 다시 검증하는 것이다. 실패가 계속되면 충돌 덤프/호스트 이벤트를 확보해 도구 환경을 조사해야 한다. 보호 프로그램이나 시스템 보안 설정은 변경하지 않았다.

설치 정보는 `out/release-2.0.0/tools/vs-installation.json`, 구성 로그는 `configure.log`, `configure-en.log`, `configure-upstream.log`, `configure-ninja.log`, `cmake-trace.log`에 남겼다. 로그는 `out/release-2.0.0/` 기준이며 Git 제외다. 설치 원본 로그는 사용자 `%TEMP%/dd_setup_20261222133208*.log`에 있다.

### 직접 빌드하여 실행한 자동 테스트

CMake 실패와 별개로 MSVC 개발자 환경에서 새 코드만 직접 컴파일·링크했다. `/O2 /DNDEBUG /MD /EHsc /std:c++20 /utf-8` Release 옵션, x64 컴파일러를 사용했다. 소스·기존 CMake·테스트의 수정은 필요하지 않았다. 서버 의존성은 현재 `network/CMakeLists.txt`에 명시된 cpp-httplib v0.70.0을 새로 받아 같은 SHA256 `afeedaf2711c84793bfd09c9a20abf1b67747163f9b0be72f860e93de8ddba55`을 검증했다. legacy 헤더·라이브러리·설정은 사용하지 않았다.

빌드 스크립트와 결과는 `out/release-2.0.0/manual/build-tests.cmd`, `manual/build.log`에 있으며 컴파일·링크 종료 코드는 0이다. 실행 파일은 `wav_input_tests.exe`, `srt_tests.exe`, `subtitle_server_helper.exe`다. 최초 배치 호출은 cmd에 슬래시 경로를 전달해 종료 코드 1이었으며, Windows 경로로 호출해 해결했다. 소스 컴파일 실패나 실패 테스트를 숨기기 위한 변경은 없다.

| 실제 실행 | 결과 | 범위 |
| --- | --- | --- |
| `manual/wav_input_tests.exe` | 종료 코드 0 | WAV 정규화·메타데이터·잘린 입력·형식 검사 |
| `manual/srt_tests.exe` | 종료 코드 0 | SRT 시간·텍스트 정규화·입력 검증 |
| `python tests/network/SubtitleServerTests.py out/release-2.0.0/manual/subtitle_server_helper.exe` | 종료 코드 0 | 실제 루프백 서버 인증·Host·JSON·응답 헤더 |
| 확장 Node 테스트 + 실제 helper | 8개 통과, 0 실패, **0 skip**, 종료 코드 0 | 이전에 skip한 네이티브 서버 조회까지 실행 |

확장 테스트에는 앞서 수동 조립한 `out/release-2.0.0/extension/`을 사용했다. 다음 환경으로 기존 3개 테스트 파일을 실행했다.

```powershell
$env:OVERLAYTRANS_EXTENSION_DIR = "$PWD/out/release-2.0.0/extension"
$env:OVERLAYTRANS_SERVER_HELPER = "$PWD/out/release-2.0.0/manual/subtitle_server_helper.exe"
node --test tests/network/extension/SubtitleClientTests.mjs tests/subtitle/extension/OverlayTests.cjs tests/command/extension/BackgroundTests.mjs
```

로그는 `out/release-2.0.0/manual/extension-tests.log`다. `reads a cue from the native authenticated server`를 실제로 통과했다. Python/Node 테스트는 자식 서버 프로세스를 종료했다. 이 결과는 개별 MSVC Release 빌드·실행 결과이며 CMake 통합 target·CTest 실행 결과로 대체하지 않는다. 실제 브라우저 설치·화면도 검증하지 않았다.

### 보완 후 판정과 남은 차단 (재부팅 전 기록)

| 검증 항목 | 최신 상태 |
| --- | --- |
| 도구 설치 여부·PATH 구분 | 조사 완료, 필수 도구 신규 설치 완료 |
| 기존 변경·문서 보존 | 유지, 원본 사본 보관 |
| Windows x64 전체 CMake 구성·Release 통합 빌드 | **차단·미검증**: 최소 프로젝트도 CMake 비정상 종료 |
| 네이티브 WAV·SRT·서버 자동 테스트 | **직접 Release 빌드 후 통과** |
| 확장 테스트의 네이티브 서버 연동 | **통과, skip 0** |
| 음성·번역 입력 검증 및 전체 CTest | **미검증**: 전체 빌드 미생성 |
| 실제 모델 통합 3개 | **미검증**: 모델은 준비됐으나 앱 통합 실행 파일 미생성 |
| 실브라우저 E2E·일본어 품질·실시간 CPU 측정 | **미검증/미측정**, GPU 필수 여부 미결정 유지 |

사용자가 요청한 이번 1단계 검증 보완은 **부분 완료**다. 도구/모델 준비 및 실행 가능한 개별 테스트는 마쳤지만, 전체 Release 빌드·CTest·실모델 통합 검증은 완료하지 못했다. 출시 계획 표의 `0. 기준선` 검증을 마치려면 이 차단을 해소해야 한다. 계획 표의 `1. 탭 입력`은 별도 구현 단계이며 이번 검증 보완에서 구현하거나 완료한 것이 아니다.

## 재부팅 후 재검증

Windows 마지막 부팅 시각은 2026-12-22 13:50:11 KST였다. 기존 변경과 출시 문서를 다시 읽고, 수정 전 문서 4개의 사본을 `out/release-2.0.0/documents-before-post-reboot/`에 보존했다. 새 사용자 파일 `docs/prompt.txt`는 수정하지 않았으며 SHA256이 작업 전후 동일함을 확인했다. 두 모델의 SHA256도 다시 확인했다.

### CMake 충돌 진단과 실행 경로 제한

재부팅 후 원래 한글 작업 경로에서 새 `post-reboot/` 구성을 시도했지만 다시 `0xC0000409`로 종료됐다. 최소 프로젝트와 공식 CMake 3.30.8, 최소 PATH에서도 재현됐다. 3.30.8 ZIP은 [Kitware 공식 배포물](https://github.com/Kitware/CMake/releases/tag/v3.30.8)의 SHA256 목록과 `ec0de3ecbc1e02ed0304d42dccdbf8f36b705af74f1783b07d612b4a02ae2808` 일치를 확인했다. 추가 도구는 `out/`에만 풀었으며 시스템 CMake나 전역 PATH를 바꾸지 않았다.

Microsoft 서명을 확인한 [Sysinternals ProcDump](https://learn.microsoft.com/en-us/sysinternals/downloads/procdump)로 최소 프로젝트의 충돌 덤프를 로컬에 수집했다. 덤프에서는 처리되지 않은 C++ 예외 `0xE06D7363`, 타입 `std::system_error`, 내부 오류 `1113 (0x459)`가 확인됐다. 이 코드는 [ERROR_NO_UNICODE_TRANSLATION](https://learn.microsoft.com/en-us/windows/win32/debug/system-error-codes--1000-1299-)이며 문자 코드페이지 변환 실패를 뜻한다. 시스템 ANSI 코드페이지는 949였다. trace의 마지막 단계는 `CMakeFindBinUtils.cmake`의 링커 `find_program` 호출이었다.

**앞선 진단을 보완한다:** 이전 최소 프로젝트는 소스·빌드 경로만 ASCII였고, CMake를 실행한 현재 작업 디렉터리는 한글 저장소 경로였다. 실행 디렉터리까지 `C:/Temp/overlaytrans-toolchain-probe-4c93071/`로 바꾸자 같은 VS 동봉 CMake와 최소 프로젝트가 정상 configure/generate됐다. 따라서 이전 실패를 재부팅 미완료만으로 설명할 수 없다. 이 환경에서는 한글 실행 경로와 문자 변환 예외의 연관 및 ASCII 실행 경로의 해결 효과를 확인했다. CMake 내부의 정확한 변환 호출 위치나 다른 환경의 재현 여부까지 확정한 것은 아니다.

저장소를 이동·복사하지 않고 `C:/Temp/overlaytrans-release-4c93071-workspace`라는 디렉터리 정션을 현재 저장소에 연결했다. **현재 작업 디렉터리, 소스·빌드·모델 인수 모두 이 ASCII 별칭을 사용**했다. 이 정션은 같은 작업 트리의 경로 별칭이며 별도 checkout이나 legacy 빌드 연결이 아니다. 기존 실패 빌드 디렉터리는 보존하고 `out/release-2.0.0/post-reboot-ascii/`를 새로 사용했다. 보호 프로그램·시스템 로캘·전역 PATH는 변경하지 않았다.

진단 자료는 `out/release-2.0.0/configure-post-reboot.log`, `trace-post-reboot.log`, `procdump-post-reboot.log`, `procdump-full-post-reboot.log`, `dumps/`에 있다. 덤프는 로컬 진단용으로만 보관하고 Git이나 원격 서비스에 올리지 않았다.

### 통합 구성·빌드 결과

VS 동봉 CMake `3.31.6-msvc6`, Visual Studio 2022 x64 생성기, MSVC `19.44.35230.0`, Windows SDK `10.0.26100.0`으로 configure/generate **종료 코드 0**, `--config Release --parallel 4` 전체 빌드 **종료 코드 0**을 확인했다. 음성 인식·번역·서버·BUILD_TESTING은 모두 ON, CUDA와 Vulkan은 OFF였다. 앱·테스트 실행 파일 6개의 PE Machine `0x8664`(AMD64)를 확인했다. 확장도 CMake target이 조립했으며 출력 7개 파일이 원본과 일치했다.

현재 CMake에 고정된 새 upstream whisper.cpp v1.8.2, llama.cpp b6666, cpp-httplib v0.70.0만 다운로드·빌드했다. legacy 소스·캐시·라이브러리를 사용하지 않았다. 소스·테스트·CMake 수정은 필요하지 않았다.

구성 중 C++ ABI 탐색 1회는 `link.write.1.tlog` 공유 위반(MSB6003)으로 실패했으나, 후속 실제 컴파일러 확인은 성공했고 configure/generate 및 최종 앱 링크까지 성공했다. 이 일시적인 탐색 실패도 구성 로그에 보존했다. pthread 탐색 실패는 Windows Threads 검사에서 `Found Threads: TRUE`로 종료됐다. upstream의 CMake 호환성 폐기 예정 경고, ccache 부재, 숫자 형변환 경고는 남아 있다. 경고 없는 빌드라고 주장하지 않는다.

### 전체 자동 테스트와 실제 모델 결과

CTest `-N`에서 기대한 **9개가 모두 등록**됐음을 확인한 뒤 전체를 한 번 실행했다. JUnit 보고서의 `tests=9`, `failures=0`, `skipped=0`, 모든 testcase의 `status=run`, CTest 종료 코드 0을 확인했다. CTest가 선택한 Python은 **3.13.2**이며 최초 수동 실행의 Python 3.11.9와 다르다. Node는 v24.18.0이다.

| 테스트 | 결과 | 실행 시간 |
| --- | --- | --- |
| `browser.extension` | 통과. 내부 Node 테스트 8/8, 실패 0, skip 0, 실제 네이티브 helper 조회 포함 | 0.50초 |
| `network.subtitle_server` | 통과. 실제 서버 인증·Host·JSON·헤더 | 0.46초 |
| `audio.wav_input` | 통과 | 0.02초 |
| `subtitle.srt` | 통과 | 0.02초 |
| `translation.input_validation` | 통과 | 0.05초 |
| `translation.generation_smoke` | 실제 Qwen 모델 통과, 출력 `안녕하세요.` | 0.63초 |
| `speech.input_validation` | 통과 | 0.02초 |
| `speech.recognition_smoke` | 실제 Whisper 모델 통과, JFK 출력에 `fellow Americans` 포함 | 1.15초 |
| `subtitle.pipeline_smoke` | 실제 두 모델로 앞 3초 WAV→원문/한국어 번역→SRT, 실패 시 기존 파일 보존 검사 통과 | 1.91초 |

전체 실제 시간은 **4.81초**, integration 라벨 3개 합산은 **3.69초**였다. 위 시간은 짧은 연결 검사의 CTest 경과 시간이며, 모델 warm/cold 통제·대표 방송 데이터·반복 측정·p50/p95를 갖춘 CPU 성능 평가가 아니다. GPU 필수 여부를 결정하는 근거로 사용하지 않는다. 모델 생성 출력과 확장 skip 수는 잘릴 수 있는 JUnit 출력만이 아니라 전체 `Testing/Temporary/LastTest.log`에서도 확인했다. 테스트가 시작한 앱·서버 프로세스는 종료됐다.

증거는 `out/release-2.0.0/`의 다음 파일에 있다.

- `configure-post-reboot-ascii.log`: 전 기능 ON configure/generate.
- `build-post-reboot-ascii.log`: 전체 Release 빌드.
- `ctest-list-post-reboot.log`: 9개 테스트 등록 목록.
- `ctest-post-reboot.log`, `ctest-post-reboot.xml`: 실행 요약과 JUnit 결과.
- `post-reboot-ascii/Testing/Temporary/LastTest.log`: 테스트 명령·모델 진단·전체 출력.

### 최신 완료 판정

요청한 **이번 기준선 검증 보완은 완료**했다. 전체 Release 통합 빌드·자동 테스트·실제 모델 통합의 기존 차단을 해소했고, skip 없이 실행한 근거를 확보했다. 출시 계획의 `0. 기준선`에 해당하며 `1. 탭 입력` 구현 완료를 뜻하지 않는다.

남은 미검증은 실제 Chrome/Edge 확장 설치·화면·전체 화면·사이트별 호환성, 아직 미구현인 탭 PCM→스트리밍 인식·번역→자동 자막, 일본어 방송 품질, 1시간 안정성, 대표 모델의 CPU 성능이다. GPU 필수 여부는 미결정이다. 한글 실행 경로의 CMake 충돌 자체는 수정하지 않았으며, 현재 검증 환경에서는 아래 ASCII 경로 절차가 필요하다.

## 검증된 빌드·테스트 재실행 방법

현재 설치된 도구와 해시 확인한 모델을 사용하는 명령이다. 먼저 원래 저장소 루트에서 실행한다. 정션 경로가 이미 있으면 대상이 현재 작업 트리와 같은지 확인하며, 다른 디렉터리를 덮어쓰지 않는다. 모델·빌드 캐시·로그는 Git에 넣지 않는다.

```powershell
$workspace = (Get-Location).Path
$alias = 'C:/Temp/overlaytrans-release-4c93071-workspace'
if (-not (Test-Path -LiteralPath $alias)) {
    New-Item -ItemType Junction -Path $alias -Target $workspace | Out-Null
} else {
    $item = Get-Item -LiteralPath $alias
    if ($item.LinkType -ne 'Junction' -or [string]$item.Target -ne $workspace) {
        throw 'Existing alias target does not match workspace'
    }
}
Set-Location -LiteralPath $alias
$cmake = 'C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe'
$ctest = Join-Path (Split-Path $cmake) 'ctest.exe'
& $cmake -S . -B out/release-2.0.0/post-reboot-ascii -G 'Visual Studio 17 2022' -A x64 -DBUILD_TESTING=ON -DOVERLAYTRANS_ENABLE_SPEECH=ON -DOVERLAYTRANS_ENABLE_TRANSLATION=ON -DOVERLAYTRANS_ENABLE_SERVER=ON "-DOVERLAYTRANS_TEST_SPEECH_MODEL=$alias/out/release-2.0.0/models/ggml-tiny.en-q5_1.bin" "-DOVERLAYTRANS_TEST_TRANSLATION_MODEL=$alias/out/release-2.0.0/models/qwen2.5-0.5b-instruct-q4_k_m.gguf"
if ($LASTEXITCODE -ne 0) { throw 'Configure failed' }
& $cmake --build out/release-2.0.0/post-reboot-ascii --config Release --parallel 4
if ($LASTEXITCODE -ne 0) { throw 'Build failed' }
& $ctest --test-dir out/release-2.0.0/post-reboot-ascii -C Release -N
if ($LASTEXITCODE -ne 0) { throw 'Test listing failed' }
& $ctest --test-dir out/release-2.0.0/post-reboot-ascii -C Release --output-on-failure
if ($LASTEXITCODE -ne 0) { throw 'Tests failed' }
```

각 명령이 실패하면 후속 명령의 성공으로 덮지 말고 실패한 단계를 기록한다.

기대하는 CTest는 `audio.wav_input`, `subtitle.srt`, `speech.input_validation`, `translation.input_validation`, `browser.extension`, `network.subtitle_server`, `speech.recognition_smoke`, `translation.generation_smoke`, `subtitle.pipeline_smoke`의 9개다. 모델 옵션·Python·Node 누락으로 테스트가 등록되지 않을 수 있으므로 `-N` 목록과 skip을 확인한다. integration 3개가 실제로 실행되어야 모델 연결 검증 완료다. 네이티브 helper 연동도 skip이 없어야 한다.

실제 모델 테스트는 영어 JFK 인식, Hello의 한국어 번역, JFK 앞 3초의 SRT 생성/실패 시 기존 파일 보존만 확인한다. 일본어 방송 품질·CPU 처리량·브라우저 E2E는 별도다. 단계 1~4 구현 후 두 브라우저에서 탭 PCM부터 자동 표시까지 실제로 실행하고, 사이트·브라우저 버전·입력 자료·지연·종료/복구 결과를 표로 추가한다. DRM/캡처 제한은 지원 제한으로 명시한다.
