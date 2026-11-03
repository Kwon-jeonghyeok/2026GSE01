# GLFW 전환 기록

## 구현 범위

- FreeGLUT 창·타이머·키보드·종료 콜백을 GLFW 3.4 창과 명시적 프레임 루프로 교체했다. 기존 FreeGLUT 헤더, import library, DLL은 제거했다.
- `ThirdParty/glfw-3.4/`에 공식 3.4 소스 배포판 전체와 라이선스를 포함했다. 버전을 고정했으며 최신 릴리스를 자동으로 받지 않는다. 로컬 통합 파일은 `GLFW.vcxproj`, `INTEGRATION.md`다.
- 솔루션의 GLFW 정적 라이브러리 프로젝트를 게임에서 ProjectReference로 참조한다. GLFW DLL, 전역 include/lib 경로, 패키지 매니저, 네트워크 다운로드, CMake 설치가 필요 없다.
- Windows / Visual Studio 2022 v143 / Windows 10 또는 11 SDK를 지원 범위로 한다. 게임의 GDI 한글 폰트와 WinSock 모니터링은 Windows 전용이므로 Linux/macOS 이식은 이 변경 범위에 포함하지 않는다.
- Debug/Release × Win32/x64 네 구성을 연결했다. 라이브러리는 대상 아키텍처로 빌드하며 CRT도 게임과 동일한 `/MDd` 또는 `/MD`를 사용한다. GLFW는 Debug에서도 최적화하고 디버그 심볼을 생성한다.
- 기존 GLEW import library는 유지했다. 대응하는 DLL 원본을 `BaseProject_SE/SimpleGame/Dependencies/bin/{Win32,x64}/`에 모으고 빌드 후 `$(OutDir)`로 자동 배포한다. 원본 DLL과 GLFW 소스는 커밋 대상이다.
- 기존 셰이더·모니터링 HTML·Art 자동 배포 타깃은 유지한다. 빌드 경로는 `$(ProjectDir)` 기준이므로 한글·공백 경로와 솔루션 이외의 작업 디렉터리에 의존하지 않는다.

## 프레임 루프와 성능

기본 실행은 `--vsync=0 --fps=0`이다. VSync와 소프트웨어 FPS 제한을 끄며, 기존 FreeGLUT의 16ms 타이머 상한을 제거한다. 드라이버 강제 동기화 설정은 여전히 영향을 줄 수 있다. 제한 없는 모드에서는 CPU/GPU 사용률과 로그 용량이 증가할 수 있다.

| 실행 인수 | 동작 |
| --- | --- |
| `--vsync=0 --fps=0` | 제한 없는 처리량 측정. 기본값 |
| `--vsync=1 --fps=0` | 모니터 주사율에 맞춰 버퍼 교환 |
| `--vsync=0 --fps=60` | 60 FPS 소프트웨어 제한 |
| `--vsync=0 --fps=62.5` | 이전 16ms 타이머의 이론적 상한과 비슷한 제한 |

FPS 제한은 0 또는 1~1000을 받는다. 제한과 VSync를 함께 사용하면 둘 다 적용된다. FPS 제한은 `glfwWaitEventsTimeout`으로 쉬면서 이벤트를 처리하고 바쁜 대기나 `glFinish`, 고정 `Sleep(16)`을 추가하지 않는다. 한 루프에서 업데이트 1회와 렌더링 1회를 수행하며 업데이트의 기존 최대 dt 50ms 제한은 유지한다. 제한 시간이 밀리면 과거 프레임을 따라잡기 위해 여러 번 렌더링하지 않는다.

OpenGL 2.0 이상 호환 컨텍스트와 기존 GLSL 1.20 경로를 유지한다. Core profile로 바꾸지 않는다. 깊이 24비트·더블 버퍼를 요청하고 MSAA와 기본 프레임버퍼 sRGB 변환은 추가하지 않는다. HDR/Bloom·인스턴싱·배칭·GPU 스키닝·메시 캐시 경로에는 변경이 없다. 실제 프레임버퍼 크기를 사용하고 DPI에 따라 요청 해상도를 자동 확대하지 않는다. 크기 변경 이벤트는 최종 크기로 모아서 렌더링 직전에 FBO를 다시 만든다.

최소 창 크기는 960×640이다. 최소화되거나 프레임버퍼가 0이면 업데이트와 렌더링을 쉬고 100ms 간격으로 이벤트를 기다린다. 모니터링 발행은 계속한다. 복원 시 이전 시간과 FPS 집계를 초기화하여 최소화 시간을 다음 프레임의 이동·공격·애니메이션에 누적하지 않는다. 포커스를 잃거나 커서가 창 밖으로 나가거나 최소화되면 게임 입력을 해제한다. 키 반복은 무시하고, 물리 키 기반으로 Shift/Caps Lock/한글 IME 전환 후에도 키 해제가 같은 키에 도달하게 했다. WASD, Space 수동 공격, E 대화, M 지도, V 점프와 F1~F5·대괄호 효과 조절을 유지한다.

## 분석 로그

`%LOCALAPPDATA%\2026GSE01\Performance\`에 기존 로그와 CSV를 남긴다.

- 시작 시 `[Window]`에 GLFW 버전·VSync·FPS 제한·프레임버퍼 크기·실제 깊이 비트·컨텍스트 버전을 기록한다.
- `[Perf]`는 약 1초마다 FPS·평균 프레임 시간·draw call 통계와 `event/update/draw/swap/wait` 평균 시간을 남긴다.
- CSV schema 4는 기존 열을 보존하고 `event_cpu_ms`, `update_cpu_ms`, `frame_wait_ms`, `loop_wall_ms`를 끝에 추가한다.
- `event_cpu_ms`: 최초 이벤트 polling. FPS 제한 중 이벤트 처리는 `frame_wait_ms`에 포함한다.
- `update_cpu_ms`: 게임 업데이트·리사이즈 처리·해당 프레임 모니터링 스냅샷 생성 비용을 포함한다.
- `draw_cpu_ms`: CPU의 draw 제출 시간이며 GPU 실행 완료 시간이 아니다. `swap_cpu_ms`에는 동기화/드라이버 대기가 포함될 수 있다.
- `loop_wall_ms`: polling부터 swap 종료까지다. 이후 CSV 쓰기와 콘솔 요약 비용은 제외된다. 전체 관측 FPS에는 해당 비용도 반영된다.
- `[Batch]` 콘솔 출력과 명시적 로그 flush를 프레임 60회마다에서 약 1초마다로 변경해 FPS 상승 시 콘솔 출력 빈도가 함께 폭증하지 않게 했다. CSV는 기존처럼 프레임별로 버퍼에 기록한다.

## 확인 상태와 사용자의 비교 절차

에이전트는 빌드·테스트 실행·게임 실행·화면 확인을 하지 않았다. 성능 저하가 없다는 실측 결과는 아직 없다. 정적 검토와 프로젝트 경로·파일·구성·공식 소스 목록 일치·DLL 아키텍처 및 원본 해시 점검만 수행했다. 점검 결과는 `GLFW_STATIC_AUDIT.json`에 남겼다.

1. 기존 `6fa0b5f`와 변경 버전을 각각 별도 checkout에서 Release/x64로 빌드한다. 같은 GPU·드라이버·해상도·효과 설정과 동일한 세이브 복사본을 사용한다. 비교 중 세이브를 덮어쓰지 않도록 백업한다.
2. 캐시와 Art 최초 로딩이 끝난 뒤 같은 마을·NPC 밀도·몬스터 수로 각각 최소 30초 관찰한다. 첫 로딩 구간과 최소화 구간은 통계에서 제외한다.
3. 변경 버전을 `--vsync=0 --fps=62.5`로 실행해 비슷한 상한에서 `draw_cpu_ms`, `update_cpu_ms`, draw call·art draw·upload·mesh creation을 비교한다. 과거 CSV에는 업데이트 시간이 없으므로 해당 항목의 전후 실측 비교는 할 수 없다.
4. `--vsync=0 --fps=0`으로 상한 없는 처리량을 별도로 측정하고, `--vsync=1` 결과와 혼합하지 않는다. 동일한 제한에서 평균/95백분위 draw·swap·loop 시간과 FPS를 비교한다. 이전 버전의 16ms 타이머·대기는 과거 draw 시간에 포함되지 않으므로 FPS 상승만으로 렌더러가 빨라졌다고 판단하지 않는다.
5. Space 공격·자동 공격 제외 대상·이동 중 Shift/Caps/IME·대화 숫자 선택·M/ESC·최소화/복원·Alt+Tab·리사이즈·닫기 저장·한글 제목/글꼴·HDR/Bloom을 확인한다.
6. Win32/x64 × Debug/Release 네 구성을 새 출력 폴더에서 빌드한다. GLFW가 먼저 빌드되고 올바른 GLEW DLL·셰이더·Art·대시보드가 자동 배포되는지 확인한다. GLFW가 필요한 DLL 목록에 나타나면 잘못된 동적 링크 설정이다.

참조: [GLFW 3.4 빌드 지침](https://www.glfw.org/docs/3.4/compile_guide.html), [입력·이벤트 지침](https://www.glfw.org/docs/3.4/input_guide.html), [창·컨텍스트 지침](https://www.glfw.org/docs/3.4/window_guide.html).
