# Sori · Windows와 Android용 로컬 MP3 플레이어

기기에 저장한 MP3를 재생하고, 가사를 보거나 원하는 구절만 반복해서 들을 수 있습니다. 인터넷 연결이나 회원 가입 없이 사용합니다.

| 기기 | 정식 버전 | 다운로드 |
| --- | --- | --- |
| Windows 11 x64 | 0.12.0 | [Sori.exe](https://github.com/REDKJW/Sori/releases/download/v0.12.0/Sori.exe) |
| Android 11 이상 | 1.3.1 | [Sori-1.3.1-release.apk](https://github.com/REDKJW/Sori/releases/download/v0.12.0/Sori-1.3.1-release.apk) |

Android판은 **Samsung Galaxy S24 Ultra(S24U)의 세로 화면과 조작 환경에 최적화**했습니다. [정식 릴리스](https://github.com/REDKJW/Sori/releases/tag/v0.12.0)에서 각 파일의 SHA-256을 확인할 수 있습니다.

## 이번 버전에서 달라진 점

- **재생 속도** — 두 기기 모두 하단의 정지 버튼 자리에 현재 배속을 표시합니다. **1×**를 눌러 0.5×, 0.75×, 1×, 1.5×, 2×, 2.5×, 3× 중에서 고르세요. 다음 곡에도 선택한 속도가 적용됩니다. Android에서는 미니 플레이어에서도 바꿀 수 있습니다.
- **Android 테마 유지** — 다크 모드 설정을 변경할 때 선택한 테마가 기본 테마로 돌아가던 문제를 수정했습니다. 기본 테마에서만 다크와 라이트를 전환할 수 있습니다. 이전 버전에서 이미 초기화됐다면 **설정 → 테마 관리**에서 원하는 테마를 한 번 다시 적용하세요.

## 첫 곡 듣기

**Windows**에서 `Sori.exe`를 실행하세요. 별도 설치 과정이 없으며 Windows 미디어 기능과 오디오 출력 장치가 필요합니다. **Ctrl+O**로 MP3를 선택하거나 파일을 창으로 끌어놓은 뒤 곡을 두 번 클릭하세요. **Space**로 재생과 일시정지를 전환합니다. 업데이트할 때는 Sori를 종료하고 기존 실행 파일을 교체하세요. EXE는 코드 서명이 없어 Windows 보안 경고가 표시될 수 있습니다.

**Android**에서 APK를 설치하고 **＋**로 MP3 파일을 추가한 뒤 곡을 누르세요. 파일 탐색기에서 MP3 파일을 골라 **공유 → Sori**로 추가할 수도 있습니다. 기존 1.3.0 테스트판을 사용 중이면 앱을 삭제하지 않고 업데이트할 수 있습니다.

- **구간 반복** — 시작과 끝에서 **A–B**를 한 번씩 누르면 해당 구간이 반복됩니다. 한 번 더 누르면 해제됩니다. Windows에서는 **L** 키로도 조작합니다.
- **가사** — **재생 중 → 가사 파일 연결**에서 LRC나 TXT를 선택하세요. 시간이 지정된 가사 줄을 누르면 해당 위치로 이동합니다.
- **이어 듣기** — 설정에서 켜면 다음 실행 시 대기열과 마지막 재생 위치를 복원합니다. 보관함과 설정은 기기별로 저장됩니다.

## 테마

기본 다크 모드와 라이트 모드에 더해 아래 세 가지 테마를 사용할 수 있습니다. **Android에는 세 테마가 내장**되어 있습니다. Windows에서는 원하는 파일을 내려받아 **설정 → 테마 관리 → 테마 불러오기**에서 열거나 창에 끌어놓고 **테마 적용**을 누르세요.

| Windows용 테마 다운로드 | 특징 |
| --- | --- |
| [컨템포러리](https://github.com/REDKJW/Sori/releases/download/v0.12.0/Sori-Contemporary.soritheme) | 회색 콘크리트와 원목 배경, 밝은 패브릭 질감의 재생 막대 |
| [하이엔드](https://github.com/REDKJW/Sori/releases/download/v0.12.0/Sori-High-End.soritheme) | 사선으로 들어오는 조명과 금빛 재생 버튼 |
| [모던 블랙](https://github.com/REDKJW/Sori/releases/download/v0.12.0/Sori-Modern-Black.soritheme) | 흑백 모래 언덕과 새, 글자 사이를 넓게 띄운 곡명 |

Windows에서 같은 이름의 예전 테마를 사용 중이라면 새 파일을 불러오고 미리보기에서 **교체 적용**을 누르세요. 음원에 앨범 표지가 있으면 테마의 기본 표지보다 먼저 표시합니다.

## 소스에서 빌드하기

저장소 루트에서 PowerShell 7로 실행합니다. 빌드 결과가 `output`의 같은 이름 파일을 교체하므로 별도 복제본을 권장합니다.

### Windows 0.12.0

[Windows 소스](src)는 C++20, Win32, Direct2D, Media Foundation과 WASAPI를 사용합니다. Visual Studio 2022의 **C++를 사용한 데스크톱 개발**, Windows SDK 10.0.22621 이상, CMake 3.24 이상을 준비하세요.

```powershell
.\build.ps1
```

FFmpeg가 PATH에 있고 활성 오디오 출력 장치가 있으면 `.\build.ps1 -Test`로 합성 음원 재생과 화면 검사를 실행할 수 있습니다.

### Android 1.3.1

[Android 소스](android/app/src/main)는 JDK 21, Android SDK 35, Android SDK Build Tools와 저장소의 Gradle 래퍼를 사용합니다. SDK가 기본 경로에 없으면 `ANDROID_HOME`과 `JAVA_HOME`을 설치 위치에 맞게 지정하세요.

```powershell
.\build-android.ps1
```

기본 명령은 정식 앱과 구분되는 디버그 앱을 만듭니다. `.\build-android.ps1 -Release -Check`는 릴리스 빌드와 Lint 검사를 실행합니다. 별도 서명 경로를 지정하지 않으면 첫 릴리스 빌드에서 `android/signing`에 로컬 키가 생성됩니다. 직접 만든 키로 서명한 앱은 공식 APK 위에 업데이트로 설치할 수 없습니다. 개인 키와 비밀번호는 공개하지 마세요.

## 제작 및 저작권

Sori의 **코드 작성**과 **테마 일러스트 생성**은 모두 **GPT 6.3 아스트라**로 진행했습니다.

**자유 이용 안내**

배포자가 권리를 가진 Sori의 소스 코드, 실행 파일, 테마와 일러스트는 개인·상업 목적으로 별도의 허락이나 비용 없이 자유롭게 사용·복제·수정·재배포할 수 있습니다. 제3자의 글꼴, 음원, 앨범 표지 등에는 해당 권리자의 이용 조건이 적용됩니다. [내장 서체와 라이선스](android/app/src/main/assets/fonts)는 각 서체와 함께 제공됩니다.
