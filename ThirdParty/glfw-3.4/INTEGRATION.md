# GLFW 3.4 저장소 통합

- 출처: https://github.com/glfw/glfw/releases/download/3.4/glfw-3.4.zip
- 원본 ZIP SHA-256: `B5EC004B2712FD08E8861DC271428F048775200A2DF719CCF575143BA749A3E9`
- 원본 소스 배포판의 파일을 수정하지 않고 포함한다. 원본 ZIP은 중복 저장하지 않는다.
- `GLFW.vcxproj`와 이 파일은 이 게임에서 추가한 통합 파일이다. 라이선스는 `LICENSE.md`다.
- `GLFW.vcxproj`는 공식 `src/CMakeLists.txt`의 공통·null·Windows 공통·Win32/WGL 파일 목록에 맞춰 21개 C 파일을 정적 라이브러리로 컴파일한다. `GLFW_DLL`·`_GLFW_BUILD_DLL`을 정의하지 않는다.
- `GLFW_INCLUDE_NONE`은 게임의 헤더 사용에만 정의한다. GLFW 소스 빌드에는 정의하면 안 된다.
- Debug/Release × Win32/x64, v143, Windows SDK 10.0, CRT `/MDd`/`/MD`, GLFW 최적화 `/O2`를 사용한다. 게임이 최종 실행 파일을 링크하며 `user32.lib`, `gdi32.lib`, `shell32.lib`, `opengl32.lib` 등 Windows SDK 라이브러리는 게임 설정에서 제공한다.
- 생성 파일: `ThirdParty/.build/glfw/<Platform>/<Configuration>/`. Git에서 제외한다. 빌드 시 인터넷·CMake·GLFW 사전 설치가 필요 없다.
- 다른 운영체제용 소스와 upstream CMake·문서·예제·테스트도 원본 배포판에 포함되어 있지만 게임 솔루션은 Windows 백엔드만 빌드한다. 예제/테스트 프로그램을 자동 빌드하거나 실행하지 않는다.
- 버전 변경 시 원본 배포판과 라이선스를 함께 갱신하고 `src/CMakeLists.txt`와 프로젝트의 파일·정의 목록을 다시 비교한다.

자세한 변경 및 성능 비교: `../../GLFW_MIGRATION.md`.
