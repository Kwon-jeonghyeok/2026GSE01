# GLEW 런타임 원본

기존 저장소의 GLEW DLL을 아키텍처별 원본 경로에 모았다. 게임 프로젝트의 `CopyRuntimeLibraries`가 Debug/Release의 `$(OutDir)`에 자동 복사한다. GLFW는 소스에서 정적으로 빌드하므로 GLFW DLL은 필요 없다.

| 대상 | 원본 | SHA-256 |
| --- | --- | --- |
| Win32 | `Win32/glew32.dll` (기존 `BaseProject_SE/Release/glew32.dll`과 동일) | `8C7805A05A321FAB37A31822EA2D2A6997DDFD130CF0A09A54A428D6E6995700` |
| x64 | `x64/glew32.dll` (기존 `BaseProject_SE/x64/Release/glew32.dll`과 동일) | `EABB3DFEC3A95F0282F10F5BA4B633E681AA5AFF19995CAD069E6E954A9CEA12` |

기존 GLEW import library 및 헤더 위치는 상위 `Dependencies/`와 `Dependencies/x64/`를 유지한다. 한 아키텍처의 DLL을 다른 아키텍처의 import library와 혼용하지 않는다.
