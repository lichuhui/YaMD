<div align="center">

# YaMD

**네이티브 C99 데스크톱 Markdown 편집기 · Typora를 기능 기준으로**

열면 바로 쓰고, 마크업은 스스로 숨으며, 파일은 항상 평범한 Markdown입니다.

[![CI](https://github.com/lichuhui/YaMD/actions/workflows/ci.yml/badge.svg)](https://github.com/lichuhui/YaMD/actions/workflows/ci.yml)
![Version](https://img.shields.io/badge/version-0.3.23-blue)
![Language](https://img.shields.io/badge/C-C99-555)
![Platform](https://img.shields.io/badge/platform-Windows%20%7C%20macOS%20%7C%20Linux-lightgrey)
[![License](https://img.shields.io/badge/license-MIT-green.svg)](LICENSE)

[简体中文](README.md) · [English](README.en.md) · [繁體中文](README.zh-TW.md) · [日本語](README.ja.md) · **한국어** · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Português](README.pt.md) · [Русский](README.ru.md)

</div>

> [!WARNING]
> **초기 개발 단계입니다(v0.3.23, 2027-01-01 기준).** Windows x64, macOS arm64, Linux x86_64 설치 패키지를 제공합니다. 핵심 편집, 작업 공간, 내보내기/가져오기, 환경 설정을 사용할 수 있으며 앱 내 자동 업데이트는 현재 Windows만 지원합니다. M7 수식/다이어그램 소스 편집, 참조 레이아웃 스냅샷, 1억 회 퍼징 테스트와 수동 대조 승인이 모두 완료되었습니다. M9 참조 소프트웨어 수동 확인, 1.0 성능/안정성 기준 검증은 진행 중입니다. 기능과 동작은 바뀔 수 있습니다.

## 다운로드 및 설치

최신 버전은 [GitHub Releases](https://github.com/lichuhui/YaMD/releases/latest)에서 받으세요.

| 파일 | 설명 |
|---|---|
| `YaMD-0.3.23-win64-setup.exe` | Windows 10 1809+ / 11 x64 설치 프로그램: `%LOCALAPPDATA%\Programs\YaMD`에 설치(관리자 권한 불필요), 시작 메뉴 바로 가기, 선택적 바탕 화면 바로 가기 및 제거 프로그램 생성. `.md` 파일 연결은 등록하지 않음 |
| `YaMD-0.3.23-win64-portable.zip` | Windows 포터블 버전: 압축을 풀고 `yamd.exe`를 바로 실행 |
| `yamd-0.3.23-Linux-x86_64.deb` | Linux x86_64(Ubuntu 20.04+ 등) 패키지: `sudo apt install ./yamd-0.3.23-Linux-x86_64.deb`로 `/usr/bin/yamd`, `.desktop` 항목, PNG/SVG 아이콘 설치 |
| `yamd-0.3.23-Linux-x86_64.tar.gz` | Linux x86_64 포터블 버전: 압축을 풀고 `usr/bin/yamd` 실행. 데스크톱 항목, 아이콘, 문서 포함 |
| `YaMD-0.3.23-macOS-arm64.dmg` | macOS 12+ Apple Silicon 디스크 이미지: 마운트 후 `YaMD.app`을 응용 프로그램으로 드래그. ad-hoc 서명이므로 첫 실행 시 마우스 오른쪽 클릭 → 열기 |
| `yamd-0.3.23-Darwin-arm64.tar.gz` | macOS 12+ Apple Silicon 포터블 버전: 압축을 풀고 `bin/yamd` 또는 `YaMD.app/Contents/MacOS/yamd` 실행 |

Windows 패키지에는 `vcruntime140.dll`이 포함되어 VC 런타임을 따로 설치할 필요가 없습니다. v0.1.0에는 업데이터가 없어 0.3.23로는 수동 업그레이드해야 하며, 0.2.0부터는 Windows에서 앱 안의 업데이트를 확인하고 설치할 수 있습니다. Linux/macOS는 새 버전을 수동으로 내려받아 업그레이드해야 합니다. 모든 릴리스 자산에는 SHA-256 다이제스트가 포함되어 있습니다.

## YaMD란

YaMD는 [CUI](https://github.com/yappologistic/CUI)를 기반으로 C99로 작성된 데스크톱 Markdown 편집기입니다. Typora 1.14.18을 기능 기준으로 삼아 "열면 바로 쓰고, 마크업은 자동으로 숨으며, 파일은 평범한 파일"이라는 경험을 유지하면서 시작 속도, 메모리 사용량, 안정성을 엄격한 기준으로 삼습니다.

브라우저 엔진을 포함하지 않고, 백그라운드에 상주하지 않으며, 텔레메트리를 수집하지 않습니다. 문서가 참조하는 원격 이미지를 로컬 캐시에 없을 때 한 번 내려받는 것 외에는 네트워크 요청을 하지 않습니다(수동 업데이트 확인 또는 자동 업데이트를 켠 경우 제외). 문서는 항상 디스크의 평문 텍스트이며, 레이아웃·커서·선택 영역은 모두 소스에서 파생되므로 저장 시 서식 손실이 없습니다.

**대상**: 로컬 폴더에서 원고, 논문, 기술 문서, 지식 베이스를 쓰는 사람. Typora에서 옮겨와 파일과 테마를 변환하지 않고 쓰고 싶은 사람. 시작 속도와 큰 문서의 쾌적함을 중시하는 사람.

**비대상**: 모바일, 웹 버전, 클라우드 동기화와 계정 시스템, 네이티브 코드를 불러오는 플러그인, 문서 내 스크립트, 텔레메트리.

## 지금 할 수 있는 것

| 영역 | 구현된 기능 |
|---|---|
| 작성 경험 | WYSIWYG 편집(렌더링/펼침/편집 상태), 소스 보기, 읽기 전용 모드. 미리보기는 소스에서 파생. 자동 저장, 10초마다 복구 스냅샷, 외부 변경 감지와 저장 전 충돌 안내, 비정상 종료 후 복구 |
| Markdown | CommonMark 0.31.2의 652개 예제 모두 통과. GFM 표, 작업 목록, 취소선, 자동 링크, tagfilter. Front Matter, 콜아웃, 위/아래 첨자와 하이라이트, 이모지, 각주, 목차 등 Typora 확장 파싱 |
| 표와 코드 블록 | 표 생성/편집, 셀 탐색, 행/열 추가·삭제, 열 너비 드래그, 행/열 드래그 재정렬, 호버 도구 모음과 드래그 핸들. 펜스 코드 구문 강조(내장 30+ 언어, 줄 단위 증분 세션과 백그라운드 분할, 줄 번호, 자동 줄바꿈, 언어 입력과 자동 완성, 사용자 정의 문법과 테마 색상) |
| 이미지 | 삽입, 크기 조절, 참조 갱신, 깨진 이미지 자리 표시 및 휴지통 연동. 로컬 및 캐시된 원격 이미지 보기. PNG(Wuffs), JPEG(libjpeg-turbo), WebP, AVIF(dav1d), SVG(resvg), GIF/BMP/TGA 디코딩. 업로드 프리셋과 취소 가능한 업로드 |
| 수식과 다이어그램 | 수식(분수, 근호, 행렬, 번호와 `\ref`)과 다이어그램(흐름도, 시퀀스 다이어그램) 조판. 읽기 보기, PDF, 이미지, HTML(인라인 SVG) 내보내기에서 렌더링. 수식/다이어그램 편집 UI는 보완 중 |
| 파일과 작업 공간 | 여러 탭과 드래그 재정렬, 저장하지 않은 탭 닫기 확인, 세션과 창 상태 복원. 왼쪽 사이드바의 파일 트리/파일 목록/개요/검색/백링크. 빠른 열기(`Ctrl+P`), 새 창, 파일 트리 작업(새로 만들기/이름 바꾸기/복제/휴지통으로 이동/경로 복사/파일 관리자에서 보기), 명령줄 `--new` / `--reopen-file` / `--new-window` |
| 내보내기와 가져오기 | HTML, PDF, PNG/JPEG 이미지, DOCX, ODT, RTF, ePub, LaTeX, MediaWiki 내보내기. 내보내기 설정, 백그라운드 실행과 취소, 선택 영역 자르기, 사용자 정의 내보내기 메뉴, 외부 명령 내보내기. HTML, LaTeX, DOCX, ePub, OPML, reStructuredText, Org, MediaWiki, DokuWiki, Textile 기본 가져오기 |
| 사용자 지정과 다국어 | 환경 설정 9개 섹션(General / Appearance / Editor / Markdown / Files / Image / Export / Spelling / Shortcuts). 사용자 정의 키 바인딩(`keybindings.jsonc`)과 충돌 감지. 자동 괄호/따옴표 짝짓기와 스마트 구두점. `themes/` 테마 파일(CSS 하위 집합, `<테마>.css` → `base.user.css` → `<테마>.user.css` 계층과 핫 리로드). 내장 중국어 간체와 영어(693개 문자열), `<설정 폴더>/lang/<id>.json` 언어 팩, 시스템 언어 자동 선택 |
| 자동 업데이트 | **Help > Check for Updates...**로 GitHub Release 확인, 릴리스 노트·다운로드 진행률·취소 표시. 다운로드 후 릴리스 자산의 SHA-256 다이제스트로 검증하고 원자적으로 저장. **Restart and Install**은 종료 후 자동으로 덮어쓰기 설치하고 다시 시작(Windows). 환경 설정 General에서 시작 시 자동 확인 켜기 가능(기본 꺼짐) |

## 자동 업데이트

- 시작 시 자동 확인은 기본 꺼짐이며 **Preferences > General > Check for updates automatically**에서 켤 수 있습니다. 켜면 시작 시 조용히 확인하고 새 버전이 있을 때만 알리며, 최신이거나 확인에 실패하면 방해하지 않습니다.
- 수동 확인: **Help > Check for Updates...**. 확인 중, 최신, 새 버전 있음(릴리스 노트), 다운로드 진행률과 취소, 재시작 설치 준비, 오류와 다시 시도 상태를 대화상자로 보여 줍니다.
- 업데이터는 Release의 `*setup.exe` 자산을 우선하고 포터블 zip은 무시합니다. 다운로드 전에 자산의 SHA-256 다이제스트(GitHub `digest`)를 요구하고, 다운로드 후 크기와 SHA-256을 검증하며 실패 시 기존 파일을 덮어쓰지 않습니다. 다이제스트가 없는 릴리스는 다운로드를 거부합니다.
- 자동 설치는 별도 PowerShell 도우미가 수행합니다. 현재 프로세스가 끝나기를 기다린 뒤 `/S`로 설치하고 `%LOCALAPPDATA%\Programs\YaMD\yamd.exe`를 다시 실행합니다. macOS/Linux 빌드는 해당 플랫폼에서 사용할 수 없다고 안내합니다.

## 플랫폼과 요구 사항

| 플랫폼 | 상태 |
|---|---|
| Windows 10 1809+ / 11 x64 | 설치 프로그램과 포터블 패키지. 전체 편집, 내보내기, 가져오기, 자동 업데이트 |
| macOS 12+(Apple Silicon) | `.dmg` / `.tar.gz` 제공(`.app` 번들 및 icns 아이콘). 편집·내보내기·가져오기 완전 지원, 자동 업데이트 미지원 |
| Linux x86_64(Ubuntu 20.04+) | `.deb` / `.tar.gz` 제공(데스크톱 항목 및 아이콘). 편집·내보내기·가져오기 완전 지원, 자동 업데이트 미지원 |

## 품질과 검증

- 테스트 스위트: 로컬 `yamd_tests` **533개 사례 / 44,012개 검사 모두 통과**(개발에 따라 수치 변동).
- 파싱: CommonMark 0.31.2 **652/652** 통과, UAX #29 문자소 클러스터 테스트, 1000만 회 텍스트 퍼징과 100만 회 편집 모델 퍼징, 24시간 ASan 소크(누적 86,503.7초 / 1.63억 회 연산, 단언 실패·소독기 보고 없음).
- 성능: 웜 스타트, 첫 프레임, 큰 문서 편집/열기/저장, 내보내기, 스크롤 등에 수치 게이트 적용. 측정 도구와 기준은 `tools/bench/` 및 `tests/data/`에 있습니다.
- CI: Windows MSVC, Linux GCC/Clang, macOS Clang 빌드와 테스트, 추가로 소독기 빌드와 성능 게이트. 릴리스 워크플로가 3개 플랫폼 패키지를 검증해 GitHub Releases에 업로드합니다.

이는 현재 작업 공간의 기록입니다. 1.0 기준과 전체 증거는 [docs/05-nfr.md](docs/05-nfr.md)와 `docs/verification/`을 참고하세요.

## 설계 원칙

1. **파일이 곧 데이터다.** 문서는 항상 디스크의 평문 텍스트입니다. 사설 데이터베이스를 두지 않으며 요청하지 않은 내용을 바꾸지 않습니다.
2. **소스가 유일한 사실이다.** 레이아웃·커서·선택 영역은 소스 오프셋에서 파생됩니다. 모든 작업은 되돌릴 수 있는 소스 변경이며 저장 시 서식 손실이 없습니다.
3. **사용자 파일을 절대 잃거나 망가뜨리지 않는다.** 데이터 안전 > 기능 > 성능 > 겉모양.
4. **기다리게 하지 않는다.** 문서가 커져도 열기, 입력, 스크롤, 검색이 멈추지 않습니다. 끝나지 않는 일은 잘라서 백그라운드로 보냅니다.
5. **시스템에 부담을 주지 않는다.** 상주 프로세스 없음, 시스템 설정 변경 없음. 필요한 로컬 파일 입출력과 명시적 네트워크 작업만 합니다.
6. **측정할 수 있어야 완료다.** 기능마다 인수 테스트, 비기능 요구마다 수치 기준이 있습니다.

## 아키텍처

```text
UI 계층        shell · editor · render · ui_cui        (CUI를 호출하는 유일한 계층)
   ↓
코어 계층      cmd · model · md · text · layout · font  (창 없이 테스트 가능)
   ↓
서비스 계층    file · workspace · io · search · config
   ↓
플랫폼 계층    Win32 · Cocoa · X11 · 글꼴 · 클립보드
```

| 설계 | 방법 | 중요한 이유 |
|---|---|---|
| 소스가 유일한 사실 | 문서 모델은 소스만 저장하고 레이아웃·커서·선택을 소스 오프셋으로 계산 | 저장 시 서식 손실 없음. 되돌리기는 소스 트랜잭션. Typora 파일과 직접 호환 |
| 피스 테이블 + 정렬된 줄 인덱스 | 원문과 삽입 부분을 피스로 저장, 편집 후 줄 인덱스를 지연 재구축 | 편집이 전체 문서를 이동하지 않음. 큰 문서 줄 찾기는 로그 시간 |
| 뷰포트 조판 | 뷰포트 근처 블록만 파싱·조판·그리기, 나머지는 추정 높이 | 프레임 작업량이 문서 길이와 분리됨 |
| 증분 파싱과 강조 | 변경 범위로 더러운 블록만 재파싱, 코드 강조는 블록 단위 증분과 백그라운드 분할 | 입력 지연이 문서 크기에 비례해 늘지 않음 |
| C99 + CUI | 창·메뉴·탭은 CUI, 조판·편집기·파서는 자체 구현 | Chromium/Node 없음. 시작 경로와 충돌 면을 통제 |
| 원자적 저장 | 같은 폴더의 임시 파일에 기록 후 원자적 교체, 주기적 복구 스냅샷 | 중단돼도 원본 파일이 손상되지 않음 |
| 테스트 가능한 구조 | 코어 계층은 CUI에 의존하지 않음. 테스트가 입력을 주입하고 그리기 결과를 읽고 숨은 창을 캡처 | 명세 테스트, 퍼징, CI 게이트 자동 실행 |

서드파티 구성 요소는 `third_party/`에 고정되어 있으며 버전, 라이선스, 빌드 대상은 [third_party/THIRD_PARTY.md](third_party/THIRD_PARTY.md)에 있습니다.

## 로드맵

| 마일스톤 | 상태 |
|---|---|
| M0 기반 · M1 텍스트 코어 · M2 Markdown 파싱 | 완료(M1 기능과 검증 완료, 최종 인수 대기) |
| M3 조판과 렌더링 · M4 WYSIWYG · M5 파일과 작업 공간 · M6 표/코드/이미지/환경 설정 | 주요 부분 완료: 텍스트 조판과 이미지 렌더링, 편집 상태 기계, 명령/IME 커밋 경로, 파일·작업 공간 루프, 표/코드 강조/이미지 상호작용, 환경 설정 9개 섹션과 i18n |
| M7 수식과 다이어그램 · M8 편집 효율 | M7 조판 코어, 실시간 미리보기 소스 편집, 오류 위치 표시, 300/60 참조 스냅샷, 1억 회 퍼징 및 수동 대조 승인 모두 완료. M8 자동 짝짓기와 스마트 구두점 구현 |
| M9 가져오기/내보내기 · M10 사용자 지정 | 9종 내보내기 형식(이미지 포함), 10종 기본 가져오기, 외부 명령 내보내기, 사용자 정의 키 바인딩, UI 언어와 언어 팩 구현. M9 참조 소프트웨어 수동 확인 진행 중 |
| M11 강화와 배포 | Windows 설치 프로그램/포터블 패키지, macOS `.app`/`.dmg`, Linux `.deb`/`.tar.gz`, 앱 아이콘/About 대화상자, Windows 앱 내 자동 업데이트 구현. Linux/macOS 자동 업데이트와 나머지 강화 항목은 예정 |

## 빌드와 실행

### 의존성

- CMake 3.20 이상
- C99 컴파일러: MSVC 2022, GCC 또는 Clang
- Rust 1.89+와 Cargo: resvg 정적 C ABI(`third_party/resvg-capi`) 빌드
- Linux: iconv(glibc 내장)
- NASM/Meson/pkg-config 불필요: dav1d는 C 소스로, libjpeg-turbo는 SIMD를 끄고 ExternalProject로 빌드
- 테스트에는 중국어 시스템 글꼴 필요: Windows는 Microsoft YaHei, macOS는 PingFang, 최소 Linux는 `fonts-wqy-microhei` 또는 `fonts-noto-cjk`
- CUI와 모든 이미지 디코더는 `third_party/`에 고정, 별도 설치나 네트워크 불필요

### Windows(MSVC + Ninja)

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### Linux / macOS

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

### 실행

```sh
./build/bin/yamd README.md
./build/bin/yamd --version
```

Windows에서 Ninja를 쓰면 `build\bin\yamd.exe`, Visual Studio 같은 다중 구성 제너레이터는 `build\bin\RelWithDebInfo\yamd.exe`입니다.

시계 변동이 큰 환경에서는 `YAMD_TEST_TIMING=0`으로 프레임 시간 출력을 유지하면서 P99/드롭 프레임 판정을 끄고, `-DYAMD_BENCH_GATE=OFF`로 성능 게이트를 끄며, 소독기 빌드는 `-DYAMD_SANITIZE=ON`을 사용합니다.

## 설정 위치

- 설정: `%APPDATA%\YaMD\config.jsonc`(Linux/macOS는 `$XDG_CONFIG_HOME/yamd/config.jsonc` 또는 `~/.config/yamd/config.jsonc`, `YAMD_CONFIG`로 재정의)
- 언어 팩: `<설정 폴더>/lang/<id>.json`
- 테마: `<설정 폴더>/themes/`
- 이미지 캐시: 기본 `<설정 폴더>/cache/images/`, 환경 설정 또는 설정 파일의 `image_cache_dir`에서 변경
- 내려받은 업데이트 설치 파일: `<설정 폴더>/updates/`

## 프로젝트 구조

```text
src/
  core/       텍스트 코어, 문서 모델, Markdown 파서, 명령 표, 조판, 글꼴, 수식과 다이어그램
  service/    파일 입출력, 설정, 테마, 구문 강조, 이미지 디코딩과 캐시, 가져오기/내보내기, 업데이터와 SHA-256
  shell/      UI: 창 셸, 캔버스 편집기, 업데이트 대화상자, 환경 설정
  app/        앱 수명 주기, 탭, 작업 공간, 백그라운드 작업
  support/    메모리 풀, 시계, 로그, 경로와 플랫폼 도우미
tests/        단위, 통합, 명세, 상호작용 테스트와 픽스처
  data/       CommonMark 0.31.2, UAX #29, 성능 기준선
tools/        벤치마크, 데이터셋, 퍼징, 릴리스 패키징(NSIS), 변이 테스트
third_party/  CUI 1.6.0과 이미지 디코더(고정 버전)
docs/         제품, 기능 매트릭스, 상호작용, 아키텍처, NFR, TDD, 위험, 검증 보고서
```

## 문서

| 문서 | 내용 |
|---|---|
| [01 제품 범위](docs/01-product-scope.md) | 대상, 범위, 비목표, Typora와의 명시적 차이 |
| [02 기능 매트릭스](docs/02-feature-matrix.md) | 159개 기능 항목별 비교, 우선순위, 마일스톤 |
| [03 상호작용과 레이아웃](docs/03-interaction-layout.md) | 창 구조, 표시 상태, 메뉴와 단축키 |
| [04 아키텍처와 데이터 모델](docs/04-architecture.md) | 계층, 데이터 모델, 스레드, CUI 부족분, 테마와 확장 |
| [05 비기능 요구](docs/05-nfr.md) | 시작, 지연, 메모리, 안정성, 보안 수치 기준 |
| [06 TDD 계획](docs/06-tdd-plan.md) | 마일스톤별 레드-그린-리팩터 순서와 인수 기준 |
| [07 위험과 우선순위](docs/07-risks-and-priorities.md) | 우선순위 판정, 축소 순서, 위험과 대응 |
| [검증 보고서](docs/verification/) | M0–M7 진행, 커버리지, 성능, 인수 기록 |

기능 ID는 `FR-영역-번호`, 비기능 ID는 `NFR-영역-번호`, 테스트 사례 ID는 `TC-영역-번호`, 마일스톤은 M0–M11입니다. 번호 규칙과 테스트 수준은 [06 §6.3](docs/06-tdd-plan.md)을 참고하세요.

## 기여하기

프로젝트는 초기 단계이며 인터페이스와 문서가 빠르게 변하고 있습니다. 제출 전 [04 §4.1](docs/04-architecture.md)과 [06 §6.2](docs/06-tdd-plan.md)을 읽고 다음을 확인하세요.

- 로컬에서 `ctest`가 통과해야 합니다.
- 버그 수정에는 먼저 실패하고 수정 후 통과하는 테스트를 함께 넣습니다.
- 코어 계층은 CUI를 호출하지 않으며, 새 UI의 CUI 호출은 `ui_cui` 어댑터 계층에 둡니다.

## 라이선스

YaMD는 [MIT 라이선스](LICENSE)로 배포됩니다. Copyright (c) 2026 YaMD contributors. 저작권 및 라이선스 고지를 복제물에 유지하면 상업적 용도를 포함해 자유롭게 사용, 수정, 재배포할 수 있습니다. `third_party/cui/`는 CUI 1.6.0(고정 커밋 `29d34e4`, 역시 MIT)입니다. 그 밖의 서드파티 구성 요소의 출처, 버전, 라이선스는 [third_party/THIRD_PARTY.md](third_party/THIRD_PARTY.md)에 있습니다.

## 참고

- [CUI](https://github.com/yappologistic/CUI): 창, 위젯, 사용자 지정 캔버스와 테스트 인터페이스
- [CommonMark 0.31.2](https://spec.commonmark.org/) / [GFM](https://github.github.com/gfm/): Markdown 파싱 인수 기준
- [UAX #29](https://www.unicode.org/reports/tr29/) / Unicode 17.0.0: 문자소 클러스터 분할
- [Typora 문서](https://support.typora.io/): 기능 기준
