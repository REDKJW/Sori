# Sori · Windows용 로컬 MP3 플레이어

PC에 저장한 MP3를 듣고, 노래에 맞춰 가사를 보며, 재생 순서와 화면을 취향에 맞게 바꿀 수 있습니다. Windows 11 x64용 시범판 **0.4.0**입니다.

**[Windows용 ZIP 다운로드](https://github.com/REDKJW/Sori/releases/download/v0.4.0-r3/Sori-0.4.0-win-x64.zip)** · [릴리스와 SHA-256](https://github.com/REDKJW/Sori/releases/tag/v0.4.0-r3) · [사용법과 단축키](output/windows/사용법.md) · [테마 만들기](output/windows/테마_작성법.md)

![컨템포러리 테마를 적용한 Sori 재생 화면](docs/images/sori-contemporary-now.png)

## 첫 곡 듣기

1. ZIP을 풀고 `Sori.exe`를 실행하세요. 설치 과정은 없습니다. Windows 미디어 기능과 오디오 출력 장치가 필요합니다.
2. **Ctrl+O**로 MP3 파일을 선택하거나 탐색기에서 플레이어로 끌어놓으세요. 여러 곡을 한꺼번에 추가할 수 있습니다.
3. 듣고 싶은 곡을 두 번 클릭하세요. **Space**로 재생과 일시정지를 전환하고 **←**와 **→**로 5초씩 이동합니다.

**설정 → 재생 동작 → 동작 설정**에서 방향키별 이동 시간과 음량 조절 간격을 바꿀 수 있습니다. 왼쪽은 7초, 오른쪽은 23초처럼 다르게 정할 수도 있습니다.

## 보관함과 가사

- **Ctrl+F**로 곡을 찾고, 별표로 즐겨찾기를 표시하세요. 곡을 재생하면 현재 목록 순서가 대기열에 복사됩니다. 이후 검색하거나 보관함에 곡을 추가해도 재생 순서는 유지됩니다.
- **재생 중 → 가사 파일 연결**에서 LRC 또는 TXT를 선택하세요. 시간이 표시된 가사를 누르면 그 부분으로 이동합니다. 한글이 깨지면 CP949로 다시 읽을 수 있습니다.
- **설정 → 이어 듣기**를 켜면 다음에 실행할 때 대기열과 위치를 일시정지 상태로 복원합니다. 처음에는 꺼져 있습니다.

## 테마 선택

**설정 → 테마 관리 → 테마 불러오기**에서 [themes 폴더](output/windows/themes)의 파일을 고르거나, `.soritheme` 파일 하나를 창으로 끌어놓으세요. 미리보기를 확인한 뒤 **테마 적용**을 누릅니다. 첫 화면은 기본 다크 모드입니다.

| 테마 | 화면 특징 | 미리보기 |
| --- | --- | --- |
| [컨템포러리](output/windows/themes/테마%20-%20컨템포러리.soritheme) | 어두운 콘크리트와 원목, 밝은 패브릭 재생 막대, 선명한 버튼 테두리 | [재생](docs/images/sori-contemporary-now.png) · [설정](docs/images/sori-contemporary.png) |
| [하이엔드](output/windows/themes/테마%20-%20하이엔드.soritheme) | 따뜻한 사선 조명과 금속 질감의 재생 막대 | [재생](docs/images/sori-afterglow.png) |

![하이엔드 테마를 적용한 Sori 재생 화면](docs/images/sori-afterglow.png)

ZIP에는 **컨템포러리와 하이엔드** 두 가지 테마가 들어 있습니다. 위 화면의 곡명과 가수명은 테스트용 예시입니다. 음원은 포함하지 않습니다.

## 파일과 개인정보

Sori는 PC에 저장된 일반 MP3 파일을 읽습니다. 네트워크 공유, 온라인 전용 파일과 바로가기는 지원하지 않습니다. 보관함에서 곡을 제거해도 원본 음원과 가사는 그대로 남습니다.

보관함, 파일 경로, 플레이리스트, 설정과 적용한 테마는 `%LOCALAPPDATA%\SoriPlayer\library.sqlite3`에 저장됩니다. 버그를 제보할 때는 이 파일을 첨부하지 말고, 화면에 개인 경로나 노래 정보가 보이는지 확인하세요.

## 소스에서 빌드

Windows 11 x64에서 Visual Studio 2022의 **C++를 사용한 데스크톱 개발**, Windows SDK 10.0.22621, CMake 3.24 이상을 준비하세요. 저장소 루트에서 PowerShell로 실행합니다.

```powershell
.\build.ps1
```

빌드 결과를 `output/windows/Sori.exe`에 복사합니다. 이 경로에서 실행 중인 Sori 창은 빌드 전에 닫아 주세요. 자동 검사도 실행하려면 FFmpeg를 PATH에 추가하고 활성 오디오 출력 장치를 연결한 뒤 아래 명령을 사용하세요.

```powershell
.\build.ps1 -Test
```

검사는 FFmpeg로 만든 합성 음원을 앱 음소거 상태로 재생하고, 시험용 DB와 화면 렌더링을 `tmp/run-*`에 저장합니다. FFmpeg는 일반 재생에 필요하지 않습니다.

| 경로 | 내용 |
| --- | --- |
| [src](src) | C++20, Win32, Direct2D와 DirectWrite, Media Foundation과 WASAPI, SQLite |
| [tests](tests) | 재생, 대기열, 설정 복구, 가사, 테마와 화면 검사 |
| [output/windows](output/windows) | 실행 파일, 사용법, 테마 작성법과 테마 2개 |
| [tools](tools) | 아이콘과 테마 제작용 PowerShell 스크립트 및 C# 보조 코드 |

앱을 빌드하거나 테마를 적용할 때는 제작 도구가 필요하지 않습니다. 자동 검사는 배포 테마 두 개와 시험 폴더에 만든 임시 데이터를 사용합니다.
