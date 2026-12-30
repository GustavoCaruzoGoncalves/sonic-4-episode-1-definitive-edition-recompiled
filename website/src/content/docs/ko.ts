import { doc, DISCORD_URL, PS3RECOMP_URL, REPO_URL, SERVER_REPO_URL } from "@/lib/config";
import type { Docs } from "./en";

const ko: Docs = {
  title: "문서", description: "Sonic 4 Episode I Recompiled 설치, 업데이트, 플레이 방법. 조작, 온라인 기능, 자주 묻는 질문의 답도 있습니다.",
  lead: "플레이하는 데 필요한 내용입니다. 더 깊은 기술 문서는 저장소에 있습니다.",
  guides: [
    { slug: "install", title: "설치와 첫 실행", description: "모든 플랫폼에서, 다운로드부터 첫 액트까지.", body: `
## 시작하기 전에

직접 소유한 정품 *Sonic the Hedgehog 4: Episode I* EU판(\`NPEB00153\`)이 필요합니다. PSN \`.pkg\` 파일과 그 \`.rap\` 라이선스입니다. 다른 판은 작동하지 않습니다.

[내 시스템용 패키지를 내려받은](/download) 다음, 아래에서 해당하는 부분을 따르세요.

## Windows

1. 설치 프로그램을 실행합니다. 현재 사용자에게만 설치됩니다. 포터블 ZIP은 폴더에 풀기만 하면 됩니다.
2. 시작 메뉴에서 **Sonic 4 Recompiled**을 열거나, 폴더의 \`Sonic4RecompLauncher.exe\`를 엽니다.
3. Windows에서 DLL이 없다고 나오면 [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe)를 설치하세요.

## Linux

- **AppImage:** \`chmod +x\`로 실행 권한을 주고 엽니다.
- **Debian, Ubuntu, Mint:** \`sudo apt install ./file.deb\`
- **Fedora:** \`sudo dnf install ./file.rpm\`. Fedora에서는 이것을 쓰세요. 시스템에 없는 SPIRV-Cross가 들어 있습니다.
- **포터블:** \`tar.gz\`를 풀고 \`Sonic4RecompLauncher\`를 실행합니다.

## Android

기기에서 APK를 열고 Android가 물으면 설치를 허용합니다. 새 버전은 이전 버전 위에 설치합니다.

## Nintendo Switch

이것은 homebrew입니다. homebrew가 이미 실행되는 콘솔이어야 하며, 그 방법은 이 프로젝트에서 다루지 않습니다.

1. ZIP의 \`switch\` 폴더를 SD 카드 최상위에 복사합니다.
2. 내 \`.pkg\`와 \`.rap\`을 카드의 아무 폴더에나 복사합니다.
3. 설치된 아무 게임이나 **R**을 누른 채 열면 전체 메모리로 Homebrew Menu에 들어갑니다. 앨범으로는 메모리가 부족합니다.
4. **Sonic 4 Launcher**를 엽니다.

## 게임 가져오기

1. 런처에서 PKG와 RAP이 든 ZIP을 고르거나, 두 파일을 하나씩 고릅니다.
2. 처음 가져올 때는 인터넷에 연결해 두세요. 패키지를 읽는 데 필요한 RPCS3 프로젝트의 공개 파일을 런처가 내려받습니다. 그다음부터는 연결 없이 됩니다.
3. 끝나면 **플레이**를 누릅니다.

Windows, Linux, Android에서는 이어서 런처가 기기를 측정해 그래픽을 고를 수 있습니다.

## 데이터가 있는 곳

| 시스템 | 폴더 |
|---|---|
| Windows | \`%LOCALAPPDATA%\\Sonic4Recomp\` |
| Linux | \`~/.local/share/Sonic4Recomp\` |
| Android | 앱 전용 저장 공간 |
| Switch | \`/switch/Sonic4Recompiled/game\` |

Windows와 Linux에서는 프로그램을 제거해도 이 폴더가 남습니다. Android에서는 앱을 제거하면 데이터도 지워집니다.` },
    { slug: "update", title: "업데이트", description: "런처에서, 또는 직접. 저장 데이터는 사라지지 않습니다.", body: `
런처는 GitHub에서 새 릴리스를 찾아, 쓰고 있는 형식의 패키지를 내려받고 설치 전에 검사합니다. 설정, 저장 데이터, 가져온 게임은 패키지에 들어 있지 않으므로 그대로 남습니다.

## 형식별 동작

| 형식 | 일어나는 일 |
|---|---|
| Windows 설치 프로그램 | 런처가 닫히고 새 설치 프로그램이 시작됩니다. |
| Windows ZIP, Linux tar.gz | 파일이 교체되고 런처가 다시 열립니다. |
| AppImage | 파일이 교체됩니다. |
| .deb 및 .rpm | 시스템이 인증을 요청합니다. |
| Android | Android가 새 APK를 확인해 달라고 합니다. |
| Switch | 파일이 교체됩니다. 런처를 다시 여세요. |

## 1.0.0에서 업데이트하기

1.0.0의 Windows ZIP, Linux tar.gz, Switch 버전은 스스로 업데이트하지 못합니다. 한 번만 직접 하세요. 새 패키지를 풀거나, 새 \`switch\` 폴더를 이전 폴더 위에 복사합니다.

## 시험판

런처는 안정 버전만 권합니다. 실험 버전은 런처의 설정에서 켤 수 있습니다.

## RecompLauncher를 쓸 때

게임을 RecompLauncher에서 실행하면 업데이트도 거기서 옵니다.` },
    { slug: "controls", title: "조작과 동작", description: "키보드, 컨트롤러, 터치, Drop Dash, Peel Out.", body: `
## 동작

버튼 이름은 PlayStation 3 컨트롤러 기준입니다. 게임에는 손에 쥔 컨트롤러의 아이콘이 나옵니다.

| 동작 | 입력 |
|---|---|
| 점프 | ×(엑스) 또는 ○(동그라미) |
| 호밍 어택 | 점프한 뒤 다시 × |
| Spin Dash | 아래를 누른 채 ×를 누르고, 아래를 놓기 |
| Drop Dash | 점프한 뒤 소닉이 착지할 때까지 □ 누르고 있기 |
| Peel Out | 위를 누른 채 ×를 누르고, 위를 놓기 |
| Super Sonic | 공중에서 △, 에메랄드 일곱 개와 링 50개 필요 |

Xbox 컨트롤러에서는 ×가 A, □가 X입니다.

## 키보드

| 키 | 버튼 |
|---|---|
| 화살표 | 방향 버튼 |
| Z | × |
| X | ○ |
| A | □ |
| S | △ |
| Q, W | L1, R1 |
| Enter | Start |
| Tab | Select |
| Esc | 빠른 메뉴 |

## Drop Dash와 Peel Out

둘 다 기본으로 켜져 있고, 원작에는 없던 동작입니다. 런처의 게임플레이 페이지에서 **원작 그대로**를 고르면 꺼집니다. 같은 옵션이 게임 안의 도움말 및 옵션, *Recomp Options*에도 있습니다. Drop Dash는 ×로도 쓸 수 있습니다.

둘 중 하나라도 켜고 낸 기록은 온라인 순위에 들지 않습니다.

## 모션 조작

스페셜 스테이지에는 원작의 모션 조작이 있습니다. 기울이면 미로가 돌고, 빠르게 들어 올리면 점프합니다. 기본은 꺼짐입니다. 게임 안의 도움말 및 옵션, 설정, *스페셜 스테이지 조작 방법*에서 켜세요.

Switch에서는 Joy-Con과 Pro 컨트롤러, Android에서는 휴대폰 센서나 컨트롤러, Windows와 Linux에서는 센서가 있는 컨트롤러를 씁니다. 지금까지 직접 손으로 테스트한 것은 Joy-Con을 끼운 Switch와 휴대폰 한 대뿐입니다.

## 빠른 메뉴

게임 중에 열리며 스테이지를 일시 정지합니다. 성능 패널과 런처로 돌아가는 항목이 있습니다.

| 시스템 | 여는 방법 |
|---|---|
| Windows, Linux | Esc, 또는 Start와 Select를 함께 |
| Android | 화면의 MENU, 뒤로, 또는 Start와 Select를 함께 |
| Switch | +와 −를 함께, 또는 화면의 MENU |

## 설정

버튼 재배치, 데드존, 감도, 진동은 런처에 있습니다. Android와 Switch에는 위치와 크기를 편집할 수 있는 터치 버튼도 있습니다.` },
    { slug: "online", title: "계정과 온라인", description: "계정으로 할 수 있는 일, 누가 무엇을 보는지, 순위를 매기는 방법.", body: `
계정은 선택 사항입니다. 계정이나 연결이 없어도 게임은 평소처럼 작동합니다. 서버는 이 프로젝트의 것입니다. PSN이 아니며 PSN 계정을 쓰지 않습니다.

## 할 수 있는 일

- 모든 기기에서 이어지는 진행 상황. 두 저장 데이터가 다르면 직접 고르고, 나머지 하나도 사본으로 남습니다.
- 한곳에 모인 도전 과제.
- 게임 자체의 순위표 메뉴.
- 런처와 [이 사이트](/community)에서 쓰는 리뷰와 댓글.
- 이 사이트, 런처, 게임에서 만나는 친구.

## 계정 만들기

[여기에서](/register) 또는 런처에서 만드세요. 같은 계정입니다. 그다음 보내 드린 코드로 이메일을 확인하세요. 친구 요청, 리뷰, 댓글, 순위 기록에 필요합니다.

## 여러 명이 쓸 때

Windows, Linux, Android에서는 한 기기에 여러 계정을 둘 수 있고, 저장 데이터와 도전 과제가 따로 있습니다. Switch에서는 콘솔 사용자마다 따로 있습니다.

## 친구

상대방이 요청을 수락하면 친구가 됩니다. 정확한 사용자 이름이 필요합니다. 친구는 내가 온라인인지, 어느 액트에 있는지, 얼마나 됐는지, 마지막으로 언제 플레이했는지 볼 수 있습니다. [내 계정](/account#friends)에서 하나씩 또는 모두 끌 수 있습니다.

## 순위

- 로그인한 채 플레이하면 기록이 전송됩니다. 오프라인에서 낸 기록은 기기에서 기다립니다.
- Drop Dash나 Peel Out을 켜고 낸 기록은 순위에 들지 않습니다.
- 각 플레이어의 기기에서 오므로 완전히 증명할 수 없습니다. 이상한 기록은 운영자의 확인을 기다립니다.

## 전송되는 것

프로필에 보이는 내용, 동기화를 켰을 때의 저장 데이터, 그리고 내 기록입니다. 게임 파일, 라이선스, 키는 절대 전송되지 않습니다. [개인정보](/privacy)를 참고하세요.` },
    { slug: "troubleshooting", title: "문제 해결", description: "알려진 문제와 해결 방법.", body: `
## 가져오기에 실패해요

- 파일은 EU판 \`NPEB00153\`의 것이어야 하고, \`.rap\`은 그 \`.pkg\`의 것이어야 합니다.
- 처음 가져올 때는 인터넷 연결이 필요합니다.

## Windows에서 DLL이 없다고 나와요

[Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe)를 설치하세요.

## Linux에서 게임이 시작되지 않아요

\`tar.gz\` 폴더에 있는 \`check-deps.sh\`를 실행하면 무엇이 없는지 알려 줍니다. Fedora에서는 \`.rpm\`을 쓰세요.

## Android에서 화면이 검게 나와요

1.1.0 이전 버전은 일부 휴대폰에서 화면이 검게 남을 수 있습니다. 최신 Adreno 그래픽 칩에서 확인되었습니다. 1.1.0에서 고쳤습니다.

## 게임이 느려요

- 런처에서 자동 그래픽을 다시 실행하거나 더 낮은 해상도를 고르세요.
- 저가형 휴대폰은 60 FPS에 못 미칩니다. 게임 속도는 프레임 속도에 따라 달라지지 않습니다.

## Switch 버전이 꺼지거나 열리지 않아요

앨범이 아니라, **R**을 누른 채 게임을 시작해 Homebrew Menu를 여세요. 첫 번째 모델(V1)만 테스트했습니다.

## "업데이트 실패"

1.0.0의 Windows ZIP, Linux tar.gz, Switch 버전은 [한 번 직접 업데이트](/docs/update)해야 합니다.

## Android가 새 버전을 거부해요

새 APK는 설치된 것과 서명이 같아야 합니다. [이 프로젝트의 릴리스](/download)에 있는 파일만 쓰세요.

## 아직 해결되지 않았나요?

기기, 버전, 무엇을 했는지 적어 [이슈를 열어](${REPO_URL}/issues) 주세요. 게임 파일이나 키는 첨부하지 마세요. [Discord](${DISCORD_URL})에서도 물어볼 수 있습니다.` },
    { slug: "faq", title: "자주 묻는 질문", description: "게임, 파일, 프로젝트에 대한 짧은 답.", body: `
## 에뮬레이터인가요?

아니요. 게임 코드를 미리 C와 C++로 변환해 시스템마다 컴파일했습니다. 플레이하는 동안에는 아무것도 변환하지 않습니다.

## 게임이 들어 있나요?

아니요. 직접 소유한 정품, 즉 EU판의 \`.pkg\`와 \`.rap\`이 필요합니다.

## 무료인가요?

네. 프로젝트 코드는 MIT 라이선스로 공개되어 있습니다.

## 공식인가요?

아니요. 팬 프로젝트이며 SEGA, Sonic Team, Sony와 관련이 없습니다.

## 어떤 언어를 지원하나요?

런처와 게임 모두 16개 언어입니다. 원작에 없던 번역은 원어민의 검토를 받지 않았습니다.

## 계정이 필요한가요?

아니요. 동기화, 순위, 친구, 커뮤니티에만 필요합니다.

## 업데이트하면 저장 데이터가 사라지나요?

아니요. 저장 데이터와 설정은 프로그램과 따로 보관됩니다.

## iPhone이나 Mac에서 되나요?

아니요. Windows, Linux, Android, Nintendo Switch 버전이 있습니다.

## 32비트 Android 휴대폰용 버전이 있나요?

아니요. 64비트 ARM 프로세서, Android 10, Vulkan이 필요합니다.

## 도울 수 있나요?

네. [풀 리퀘스트와 이슈](${REPO_URL})를 환영하며, 번역 검토도 큰 도움이 됩니다.` },
    { slug: "technical", title: "기술 문서", description: "런타임, 렌더러, 빌드, 서버에 대해 읽을 수 있는 곳.", body: `
이 문서들은 저장소에 있으며 영어로 되어 있습니다.

## 게임

- [빌드 방법](${doc("BUILDING.md")})
- [테스트한 것과 하지 않은 것](${doc("DEVELOPMENT_STATUS.md")})
- [프레임 타이밍](${doc("docs/FRAME_TIMING.md")}): 게임 속도를 프레임 속도에서 분리한 방법
- [스테이지 전체에서 60 FPS](${doc("docs/PERFORMANCE_60FPS_FULL_LEVEL.md")})
- [Recomp Options](${doc("docs/RECOMP_OPTIONS.md")}): 게임 안의 설정 화면
- [가져오기에 필요한 파일](${doc("docs/KEYS.md")})과 그 이유
- [타사 고지](${doc("THIRD_PARTY_NOTICES.md")})

## 그 밖에

- [온라인 서버](${SERVER_REPO_URL}), Rust로 작성
- [ps3recomp](${PS3RECOMP_URL}), 런타임의 바탕이 된 도구 모음` },
  ],
  legal: { title: "법적 고지", description: "Sonic 4 Episode I Recompiled은 독립적인 팬 프로젝트입니다. 소유권, 라이선스, 연락처.", body: `
## 독립 프로젝트

Sonic 4 Episode I Recompiled은 팬이 만듭니다. SEGA, Sonic Team, Sony Interactive Entertainment, Nintendo와 제휴하거나 허가, 후원, 승인을 받지 않았습니다.

## 이름과 그림

*Sonic the Hedgehog*와 *SEGA*는 SEGA Corporation의 상표입니다. *PlayStation*과 *PS3*는 Sony Interactive Entertainment의 상표입니다. *Nintendo Switch*는 Nintendo의 상표입니다. 그 밖의 이름은 각 소유자의 것입니다.

게임과 캐릭터, 음악, 그림은 SEGA의 소유입니다. 이 사이트의 영상과 이미지는 프로젝트에서 녹화했으며 소개하는 목적으로만 보여 줍니다.

## 배포하는 것

패키지에는 게임 파일, 라이선스, PlayStation 3 키가 들어 있지 않습니다. 플레이하려면 각자 소유한 정품을 사용합니다.

## 라이선스

프로젝트를 위해 작성한 코드는 [MIT 라이선스](${doc("LICENSE")})를 따릅니다. 다른 구성 요소는 [각자의 라이선스](${doc("THIRD_PARTY_NOTICES.md")})를 유지합니다. 이 사이트의 글꼴인 Kanit, Exo 2, Inter는 SIL Open Font License를 따릅니다.

## 플랫폼 아이콘

Linux 마스코트 Tux는 Larry Ewing(lewing@isc.tamu.edu)이 The GIMP로 만들었습니다. Android 로봇은 Google이 만들고 공유한 저작물을 복제한 것이며 [Creative Commons 3.0 저작자표시 라이선스](https://creativecommons.org/licenses/by/3.0/)의 조건에 따라 사용합니다. Windows와 Nintendo Switch 아이콘은 이 사이트를 위해 그린 것이며 해당 브랜드의 로고가 아닙니다.

## 권리자

여기 있는 내용이 권리와 관련된다면 [이슈를 열어](${REPO_URL}/issues) 주세요.` },
  privacy: { title: "개인정보", description: "이 사이트와 온라인 서버가 보관하는 정보, 보관 기간, 삭제하는 방법.", body: `
## 사이트를 방문할 때

광고도, 방문 분석도, 타사 스크립트도 없습니다. 릴리스 목록은 GitHub에서 오지만, 브라우저가 아니라 이 사이트의 서버가 요청합니다. 다운로드는 GitHub에서 바로 이루어집니다.

## 쿠키

메뉴에서 언어를 고르면 그 선택을 저장합니다. 로그인하면 네 개가 더 생기며, 모두 세션에 필요합니다. 그전에는 하나도 없습니다.

| 쿠키 | 내용 |
|---|---|
| \`s4_lang\` | 선택한 언어, 1년 동안 |
| \`s4_access\` | 내 세션, 15분 동안 |
| \`s4_refresh\` | 세션 갱신, 최대 60일 |
| \`s4_device\` | 이 브라우저용 임의의 숫자. 다시 로그인해도 기기가 늘어나지 않게 합니다 |
| \`s4_signed_in\` | 세션이 있다고 페이지에 알려 줍니다 |

스크립트는 마지막 것만 읽을 수 있습니다. 로그아웃하면 세션이 지워지며, 언어와 기기 번호는 남습니다.

## 내 계정

계정은 프로젝트의 온라인 서버에 속하며 런처와 게임에서 쓰는 것과 같습니다. 이 사이트에는 자체 데이터베이스가 없습니다.

| 보관하는 것 | 기간 |
|---|---|
| 사용자 이름, 이메일, 보호된 형태의 비밀번호(Argon2id) | 계정을 삭제할 때까지 |
| 연결된 기기 | 해제할 때까지 |
| 로그인 기록, IP 주소 제외 | 90일 |
| 동기화된 저장 데이터 | 최근 50개, 삭제할 때까지 |
| 도전 과제, 기록, 리뷰 | 해당 항목이나 계정을 삭제할 때까지 |
| 지금 플레이 중인 것 | 현재 순간만, 기록은 남기지 않음 |
| 런처에서 보낸 문제 보고 | 180일 |

이메일은 다른 플레이어에게 절대 보이지 않습니다. 친구와 다른 플레이어에게 무엇을 보일지는 [내 계정](/account#settings)에서 고릅니다.

## 모두 삭제하기

[내 계정의 설정](/account#settings)에서 *내 계정 삭제*를 누르면 계정과 거기에 속한 것이 지워집니다. 내 댓글에 다른 사람이 쓴 답글은 내 이름과 글 없이 남습니다. 운영 기록과 계정 활동 기록은 보관됩니다. 기기의 저장 데이터는 건드리지 않습니다.` },
};
export default ko;
