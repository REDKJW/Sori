# Sori · Windows와 Android용 로컬 오디오 플레이어

기기에 저장한 음악을 듣고 가사를 보며 원하는 구간을 반복할 수 있습니다. 인터넷 연결이나 회원 가입 없이 사용합니다.

## 다운로드

| 배포 구분 | Windows 11 x64 | Android 11 이상 | Android 내장 파일 테마 |
| --- | --- | --- | --- |
| **[정식판](https://github.com/REDKJW/Sori/releases/tag/v0.13.1)** | [0.13.1 EXE](https://github.com/REDKJW/Sori/releases/download/v0.13.1/Sori.exe) | [1.4.1 APK](https://github.com/REDKJW/Sori/releases/download/v0.13.1/Sori-1.4.1-release.apk) | 3종 |
| [테스트판](https://github.com/REDKJW/Sori/releases/tag/test-win-0.14.0-android-1.5.1) | [0.14.0 EXE](https://github.com/REDKJW/Sori/releases/download/test-win-0.14.0-android-1.5.1/Sori.exe) | [1.5.1 APK](https://github.com/REDKJW/Sori/releases/download/test-win-0.14.0-android-1.5.1/Sori-1.5.1-release.apk) | 향수 테마 포함 6종 |

두 버전 모두 기본 다크·라이트 모드를 제공합니다. Android판은 **Samsung Galaxy S24 Ultra(S24U)의 세로 화면과 조작 환경에 최적화**했습니다.

Windows는 설치 없이 실행합니다. EXE에 코드 서명이 없어 Windows에서 경고가 뜰 수 있습니다. Android는 두 APK가 같은 인증서로 서명돼 기존 앱 위에 새 버전을 설치할 수 있습니다. **앱을 삭제하면 보관함과 앱 안의 음원 사본이 지워질 수 있습니다.**

## 정식판에서 음악 듣기

MP3, FLAC, M4A(AAC-LC), ADTS AAC, 16비트 PCM WAV, Ogg Vorbis와 Ogg Opus를 재생합니다. Android에서 지원되는 세부 형식은 기기의 디코더에 따라 달라질 수 있습니다.

- **Windows** · **Ctrl+O**로 음원을 고르거나 창에 끌어 놓고 곡을 두 번 클릭하세요. **Space**로 재생과 일시정지를 전환합니다. 업데이트할 때는 Sori를 종료한 뒤 실행 파일을 교체하세요.
- **Android** · **＋**로 음원을 추가하거나 파일 탐색기에서 **공유 → Sori**를 선택하세요. 추가한 곡을 누르면 재생합니다.
- **속도와 음향** · 재생 막대에서 **1×**를 눌러 0.5×부터 3×까지 속도를 고르세요. 설정에서 음량 평준화와 이퀄라이저를 켤 수 있습니다.
- **가사와 반복** · **재생 중 → 가사 파일 연결**에서 LRC나 TXT를 선택하세요. 반복할 구간의 처음과 끝에서 **A–B**를 누르세요. 한 번 더 누르면 해제됩니다.

## 테스트판에서 달라진 점

작은 소리를 더 세밀하게 조절하는 **저음량 정밀 조절**, 곡 안의 강약 차이를 줄이는 **야간 모드**, 출력 장치별 **좌우 밸런스**를 추가했습니다. 기존 설치에서는 저장한 음량과 선형 방식을 유지합니다. Android의 야간 모드는 기기와 출력 경로에 따라 지원 여부가 달라집니다. 자세한 변경 사항과 검증 범위는 [테스트판](https://github.com/REDKJW/Sori/releases/tag/test-win-0.14.0-android-1.5.1)에서 확인하세요.

## 테마

Windows에서는 JSON 형식의 `.soritheme` 파일을 내려받아 Sori 창에 끌어놓고 **테마 적용**을 누르세요. **설정 → 테마 관리 → 테마 불러오기**에서도 열 수 있습니다. Android는 테마 관리에서 내장 테마를 선택하면 됩니다.

**두 버전 공통** · [컨템포러리](https://github.com/REDKJW/Sori/releases/download/v0.13.1/Sori-Contemporary.soritheme) · [하이엔드](https://github.com/REDKJW/Sori/releases/download/v0.13.1/Sori-High-End.soritheme) · [모던 블랙](https://github.com/REDKJW/Sori/releases/download/v0.13.1/Sori-Modern-Black.soritheme)

이번 테스트판부터 기존에 공개하지 않았던 향수 테마 세 가지를 추가했습니다.

- **[Inspired by 100%](https://github.com/REDKJW/Sori/releases/download/test-win-0.14.0-android-1.5.1/Sori-Inspired-by-100.soritheme)** · 저광택 은색 배경에 유리 매듭을 기본 표지로 썼습니다.
- [Satin Mood](https://github.com/REDKJW/Sori/releases/download/test-win-0.14.0-android-1.5.1/Sori-Inspired-by-Satin-Mood.soritheme)(사틴 무드)와 [Encre Noire](https://github.com/REDKJW/Sori/releases/download/test-win-0.14.0-android-1.5.1/Sori-Inspired-by-Encre-Noire.soritheme)(앙크르 누아)는 아직 완성도가 아쉬워 임시판으로 공개합니다.

## 소스에서 빌드하기

이 저장소와 GitHub의 자동 소스 압축 파일은 **정식판 Windows 0.13.1과 Android 1.4.1**에 대응합니다. 테스트판 실행 파일과 추가 테마는 위 테스트판에서 받으세요. 저장소 루트에서 PowerShell 7을 사용합니다.

### Windows 0.13.1

[Windows 소스](src)는 C++20, Win32, Direct2D, Media Foundation과 WASAPI를 사용합니다. Visual Studio 2022의 **C++를 사용한 데스크톱 개발**, Windows SDK 10.0.22621 이상과 CMake 3.24 이상을 준비하세요.

```powershell
.\build.ps1
```

실행 파일은 `build/Release/Sori.exe`에 생성됩니다. FFmpeg가 PATH에 있고 활성 오디오 출력 장치가 있으면 `.\build.ps1 -Test`로 합성 음원과 화면 검사를 실행할 수 있습니다.

### Android 1.4.1

[Android 소스](android/app/src/main)는 JDK 21, Android SDK 35, Android SDK Build Tools와 저장소의 Gradle 래퍼를 사용합니다. 필요하면 `JAVA_HOME`과 `ANDROID_HOME`을 설치 경로에 맞게 지정하세요.

```powershell
.\build-android.ps1
```

기본 명령은 디버그 앱을 생성합니다. `.\build-android.ps1 -Release -Check`는 릴리스 빌드와 단위 검사, Lint, 계측 테스트 APK 빌드를 실행합니다. 결과는 `android/app/build/outputs/apk`에 있습니다. 별도 서명 경로를 지정하지 않으면 첫 릴리스 빌드에서 `android/signing`에 로컬 키를 생성합니다. 직접 만든 키로 서명한 앱은 공식 APK 위에 업데이트로 설치할 수 없습니다. 개인 키와 비밀번호는 공개하지 마세요.

## 제작 및 저작권

Sori의 **코드 작성**과 **테마 일러스트 생성**은 모두 **GPT 6.3 아스트라**로 진행했습니다.

배포자가 권리를 가진 Sori의 소스 코드, 실행 파일, 테마와 일러스트는 개인·상업 목적으로 별도의 허락이나 비용 없이 자유롭게 사용·복제·수정·재배포할 수 있습니다. 제3자의 글꼴, 라이브러리, 음원, 앨범 표지 등에는 해당 권리자의 이용 조건이 적용됩니다. [내장 서체와 라이선스](android/app/src/main/assets/fonts) 및 [Windows 오디오 라이브러리 고지](vendor/xiph/NOTICE.txt)를 참고하세요.
