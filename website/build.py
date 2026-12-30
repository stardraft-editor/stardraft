"""Builds the StarDraft 2 website (served at https://stardraft.app) from the roadmap, docs/project/ROADMAP.md in this
repository: index.html, privacy.html and a copy of the folders here (assets/ and any other) in the output folder.

ROADMAP.md is the source. The page shows its "## Now", "## Next" and "## Later" sections (those it has). An item is
"- [ ] **R<n> Title.** *Tag:* area." and then, indented, a short paragraph that tells what the feature is.
The page shows the title and that paragraph. The paragraphs after it are only in ROADMAP.md.

    python -I website/build.py --out <dir>                          the site in <dir>, with ../docs/project/ROADMAP.md
    python -I website/build.py --out <dir> --roadmap <ROADMAP.md>   ... with another ROADMAP.md

The output is not committed. The Website workflow (.github/workflows/website.yml) builds it with the help pages
(<dir>/help/) after a push to master that changes them, and publishes it on GitHub Pages.

The page is in English and Korean: a script in it swaps each text (data-i18n) for its Korean from KO, KO_PERSONAS,
KO_INTROS, KO_TAGS and KO_ROADMAP below, by the browser's language or the EN | KR switch. A roadmap item without Korean
stays in English, and the build says which ones.

The screenshots in assets/shots are datashots of the program (stardraft-testing.exe), all in a 2100 x 1300 window and cut to the same
1890 x 1260 box (x 8 or 202, y 30), as WebP. The Data workspace needs this width: narrower, its pages go to one column.
Program options > Language must be English for them (it is read even in test runs), except korean.webp. Set it
back to the value it had before.
assets/social.jpg (the preview in Discord and other sites) is map.webp at 1200 x 800, JPEG quality 85.
    stardraft-testing.exe <map> --datashots <dir> rpgdemo:   (makes the AshenCrown project)
    stardraft-testing.exe "(2)Crescent Dyne.scm" --datashots <dir> winsize:2100x1300 view:hd cam:1900:2600:0.7 ws:map
        new:generate
    stardraft-testing.exe "Cave Wars v012.scx" --datashots <dir> winsize:2100x1300 view:hd cam:3067:3058:0.7 ws:map
        quick:units:protoss  (quick.webp: the picker pasted over the map, with a soft shadow)
    stardraft-testing.exe <dir>/AshenCrown/AshenCrown.eds --datashots <dir> winsize:2100x1300 trig:2:2 ws:data units:20
        weapons:0 buttons:51 images:239
    stardraft-testing.exe "(1)Underdogs03.scx" --datashots <dir> winsize:2100x1300 brec:0:40000  (frame f00220.png)
    In Korean: AshenCrown.eds ... trig:2:2 options:  (korean.webp: options_dark.png over the dimmed triggers page)
"""
import argparse
import html
import json
import pathlib
import re
import shutil
import sys

ROOT = pathlib.Path(__file__).resolve().parent
ROADMAP = ROOT.parent / "docs" / "project" / "ROADMAP.md"
SITE = "https://stardraft.app/"
ICONS = ROOT / "assets" / "icons"  # copies of the program's UI icons (tools/icongen/out/ui/theme)
REPO = "https://github.com/stardraft-editor/stardraft"
DISCORD = "https://discord.gg/JBMCwSRJBm"
FEEDBACK = "https://discord.com/channels/1558446827391418458/1559379661111304262"  # the #feedback forum
VIDEO = "pUr3eruPKA4"
EUDDRAFT = "https://github.com/armoha/euddraft"

# The kinds of projects (and the groups that make them): id, name, UI icon, the features it gets.
PERSONAS = [
    ("melee", "Melee map makers", "terrain",
     "Paint terrain with brushes, spray, fill, replace and symmetry, or generate a full map. See the town area of "
     "each base, in HD, SD or Carbot graphics, and simulate melee mining and fights (experimental)."),
    ("ums", "UMS & campaign makers", "flag",
     "A modern classic trigger editor, unit, upgrade and technology settings, and mission briefings with preview."),
    ("eud", "EUD map makers", "triggers",
     "Edit unit, weapon, image and sprite data, and write triggers as blocks in plain sentences, or in your own "
     "epScript files. Checks find EUD errors and desyncs before you build, and the simulation (experimental) lets "
     "your custom units fight."),
    ("mod", "Mod makers", "molecule",
     "Integrated mod editing: make maps with your custom mod files, and manage them in one place. For mods for "
     "both StarCraft: Remastered and 1.16.1."),
]
BUCKETS = ["Now", "Next", "Later"]

# The page's texts. The English ones are the source; KO has the same keys. The roadmap's English is ROADMAP.md; its
# Korean is in KO_ROADMAP (by item id: the title and the summary), KO_INTROS and KO_TAGS.
_ISSUES = REPO + "/issues"
EN = {
    "description": "StarDraft 2 is a StarCraft creation suite for map and mod creators that aims to be the spiritual successor to "
                   "StarDraft by Camelot Systems.",
    "lede": "A StarCraft creation suite for map and mod creators. Built by the community, for the community.",
    "heritage": "StarDraft 2 aims to be the spiritual successor to StarDraft, the 1998 editor by Camelot Systems that "
                "powered the StarCraft modding community of the early 2000s.",
    "download": "Download for Windows", "download.mac": "Download for macOS", "download.linux": "Download for Linux",
    "discord": "Join the Discord", "builds": "All downloads: Windows, macOS (Apple silicon) and Linux (AppImage)",
    "shots": "Screenshots", "shot": "Screenshot", "prev": "Previous screenshot", "next": "Next screenshot",
    "close": "Close", "of": "{k} of {n}",
    "cap1": "Map editing in HD, SD or Carbot graphics",
    "cap2": "Quick search: press Q to find any unit or tile",
    "cap3": "Terrain generation from a tileset, amounts and shape",
    "cap4": "EUD triggers as blocks, with the epScript beside them",
    "cap5": "Unit editing with a live range preview",
    "cap6": "Weapon editing: damage for each size, upgrades and range",
    "cap7": "Button set editing with a live command card",
    "cap8": "iScript player for every unit animation",
    "cap9": "Briefing editing with a timeline and preview",
    "cap10": "Multi-language support",
    "alt1": "The Map workspace in HD graphics: the jungle map Crescent Dyne",
    "alt2": "The quick picker over the map Cave Wars: protoss typed, and the matching units",
    "alt3": "The new map page: a generated jungle map with sliders for each terrain and the shape",
    "alt4": "The Triggers workspace: a hero power on the Q key as blocks, and its epScript",
    "alt5": "The Data workspace: Jim Raynor with changed hit points and armor, and his weapon ranges",
    "alt6": "A weapon in the Data workspace: its damage against each unit size and upgrade, and its range",
    "alt7": "Infested Kerrigan's button set: its buttons, their command card and the selected button's fields",
    "alt8": "The image player: the marine's animations, played frame by frame",
    "alt9": "The Briefing workspace of Underdogs: Kerrigan and Raynor talk in the preview, beside the briefing actions",
    "alt10": "Program options in Korean, over the Triggers workspace in Korean",
    "who": "Who it is for", "video": "StarDraft 2 video", "roadmap": "Roadmap",
    "sourced": f'Sourced from <a href="{_ISSUES}">user reports</a> and <a href="{FEEDBACK}">feedback</a>. Frequent releases are planned.',
    "Now": "Now", "Next": "Next", "Later": "Later", "empty": "Nothing listed yet.", "link": "Link to this item",
    "soon": "Coming soon", "feedback": "Feedback",
    "way1": "In StarDraft 2", "way1text": "Right-click the part that is wrong and select <em>Report feedback on &hellip;</em>",
    "way2": "On Discord", "way2text": f'Post in the <a href="{FEEDBACK}">#feedback</a> channel.',
    "way3": "On GitHub", "way3text": f'<a href="{_ISSUES}">Open an issue</a>.',
    "changelog": "Changelog", "report": "Report a problem", "privacy": "Privacy", "help": "Help",
    "thanks": f'StarDraft 2 would not be possible without <a href="{EUDDRAFT}">euddraft</a>, which powers all of its '
              'EUD editing, or without the research of the StarCraft mapping and modding community at '
              '<a href="https://staredit.net">staredit.net</a>.',
    "notice": "StarDraft 2 is not associated with Blizzard Entertainment. It needs an installation of StarCraft to work.",
}
KO = {
    "description": "StarDraft 2는 맵·모드 제작자를 위한 스타크래프트 제작 도구 모음으로, Camelot Systems의 StarDraft를 잇는 "
                   "정신적 후속작을 목표로 합니다.",
    "lede": "맵·모드 제작자를 위한 스타크래프트 제작 도구 모음. 커뮤니티가, 커뮤니티를 위해 만듭니다.",
    "heritage": "StarDraft 2는 2000년대 초 스타크래프트 모딩 커뮤니티를 이끈 1998년 Camelot Systems의 에디터, StarDraft의 "
                "정신적 후속작을 목표로 합니다.",
    "download": "Windows용 다운로드", "download.mac": "macOS용 다운로드", "download.linux": "Linux용 다운로드",
    "discord": "Discord 참여하기", "builds": "모든 다운로드: Windows, macOS(Apple 실리콘), Linux(AppImage)",
    "shots": "스크린샷", "shot": "스크린샷", "prev": "이전 스크린샷", "next": "다음 스크린샷", "close": "닫기",
    "of": "{n}장 중 {k}",
    "cap1": "HD·SD·Carbot 그래픽으로 맵 편집",
    "cap2": "빠른 검색: Q를 눌러 유닛이나 타일 찾기",
    "cap3": "타일셋, 비율, 모양으로 지형 생성",
    "cap4": "블록으로 만드는 EUD 트리거와 바로 옆의 epScript",
    "cap5": "실시간 사거리 미리보기와 함께하는 유닛 편집",
    "cap6": "무기 편집: 크기별 피해, 업그레이드, 사거리",
    "cap7": "실시간 명령 카드와 함께하는 버튼 세트 편집",
    "cap8": "모든 유닛 애니메이션을 재생하는 iScript 플레이어",
    "cap9": "타임라인과 미리보기로 브리핑 편집",
    "cap10": "다국어 지원",
    "alt1": "HD 그래픽의 맵 작업 공간: 정글 맵 Crescent Dyne",
    "alt2": "Cave Wars 맵 위의 빠른 검색: protoss를 입력하고 일치하는 유닛이 표시됨",
    "alt3": "새 맵 페이지: 생성된 정글 맵과 지형별 비율, 모양 슬라이더",
    "alt4": "트리거 작업 공간: Q 키로 쓰는 영웅 능력 블록과 그 epScript",
    "alt5": "데이터 작업 공간: 체력과 방어력을 바꾼 짐 레이너와 무기 사거리",
    "alt6": "데이터 작업 공간의 무기: 유닛 크기와 업그레이드별 피해, 사거리",
    "alt7": "감염된 케리건의 버튼 세트: 버튼, 명령 카드, 선택한 버튼의 항목",
    "alt8": "이미지 플레이어: 마린의 애니메이션을 프레임 단위로 재생",
    "alt9": "Underdogs의 브리핑 작업 공간: 미리보기에서 케리건과 레이너가 대화하고, 옆에 브리핑 액션이 있음",
    "alt10": "한국어로 된 프로그램 옵션과 한국어 트리거 작업 공간",
    "who": "이런 분들을 위해", "video": "StarDraft 2 영상", "roadmap": "로드맵",
    "sourced": f'사용자 <a href="{_ISSUES}">제보</a>와 <a href="{FEEDBACK}">피드백</a>을 바탕으로 정합니다. 자주 릴리스할 예정입니다.',
    "Now": "지금", "Next": "다음", "Later": "나중에", "empty": "아직 없습니다.", "link": "이 항목 링크",
    "soon": "출시 예정", "feedback": "피드백",
    "way1": "StarDraft 2에서",
    "way1text": "잘못된 부분을 마우스 오른쪽 버튼으로 클릭하고 <em>피드백 보고: &hellip;</em>를 선택하세요.",
    "way2": "Discord에서", "way2text": f'<a href="{FEEDBACK}">#feedback</a> 채널에 글을 남겨 주세요.',
    "way3": "GitHub에서", "way3text": f'<a href="{_ISSUES}">이슈를 여세요</a>.',
    "changelog": "변경 내역", "report": "문제 신고", "privacy": "개인정보 처리방침", "help": "도움말",
    "thanks": f'StarDraft 2의 모든 EUD 편집은 <a href="{EUDDRAFT}">euddraft</a>로 이루어집니다. euddraft와 '
              '<a href="https://staredit.net">staredit.net</a>의 스타크래프트 맵·모드 제작 커뮤니티가 쌓아 온 연구가 없었다면 '
              "StarDraft 2는 없었을 것입니다.",
    "notice": "StarDraft 2는 Blizzard Entertainment와 관련이 없습니다. 사용하려면 스타크래프트가 설치되어 있어야 합니다.",
}
KO_PERSONAS = {
    "melee": ("밀리 맵 제작자", "브러시, 스프레이, 채우기, 바꾸기, 대칭으로 지형을 칠하거나 맵 전체를 생성하세요. 각 기지의 "
                              "타운 영역을 HD, SD, Carbot 그래픽으로 확인하고, 밀리 채굴과 전투를 시뮬레이션할 수 있습니다(실험적)."),
    "ums": ("유즈맵·캠페인 제작자", "현대적인 클래식 트리거 에디터, 유닛·업그레이드·기술 설정, 미리보기가 있는 미션 브리핑. "
                                 "캠페인 프로젝트는 곧 지원됩니다."),
    "eud": ("EUD 맵 제작자", "유닛, 무기, 이미지, 스프라이트 데이터를 편집하고, 트리거를 평범한 문장으로 된 블록이나 직접 만든 "
                            "epScript 파일로 작성하세요. 빌드하기 전에 EUD 오류와 디싱크를 검사하고, 시뮬레이션(실험적)으로 "
                            "커스텀 유닛끼리 싸워 볼 수 있습니다."),
    "mod": ("모드 제작자", "통합 모드 편집: 커스텀 모드 파일로 맵을 만들고 한곳에서 관리하세요. 스타크래프트: 리마스터와 1.16.1 "
                         "모드를 모두 지원합니다."),
}
KO_INTROS = {
    "Now": "1.0에 필요한 것: 안정적인 프로그램, 그리고 작업을 잃지 않는 것.",
    "Next": "1.0 이후: StarDraft 2를 더 강력한 제작 도구로 만듭니다.",
    "Later": "스타크래프트 창작의 다음 진화를 가능하게 할 방법을 탐구합니다.",
}
KO_TAGS = {"Terrain": "지형", "UMS": "유즈맵", "Capability": "기능", "Mods": "모드", "Platform": "플랫폼"}
KO_ROADMAP = {
    "R77": ("새 테마", "자치령, 기사단, 군단: StarDraft 2를 테란, 프로토스, 저그의 모습으로 바꾸는 세 가지 테마."),
    "R76": ("계속 열리는 프로젝트", "1.0에서 만든 프로젝트, 트리거, 설정은 이후의 모든 버전에서 열립니다."),
    "R75": ("믿을 수 있는 Cosmonarchy 맵", "StarDraft 2가 저장한 모든 맵을 Cosmonarchy에서 열 수 있고, 모드의 지형이 올바른 경계 타일로 이어집니다."),
    "R74": ("믿을 수 있는 트리거", "EUD, 클래식, 동적 트리거의 모든 조건, 액션, 값이 게임에서 설명 그대로 동작합니다."),
    "R73": ("모든 컴퓨터에서 안정적으로", "Windows, macOS, Linux에서 오래된 그래픽 카드와 새 그래픽 카드 모두로 StarDraft 2가 시작되고 실행되며, 작업을 잃지 않습니다."),
    "R72": ("격납고 수 설정", "트리거 블록으로 유닛의 스캐럽, 인터셉터, 스파이더 마인 수를 원하는 숫자로 설정합니다."),
    "R71": ("경사로 수정", "StarDraft 2가 만드는 경사로(경사로 브러시, 지형 > 사용자 지정 경사로, 맵 생성, 대칭)가 타일셋마다 "
                      "올바른 타일을 쓰고, 낮은 땅에서 높은 땅까지 걸어갈 수 있으며, 유닛이 끼는 곳이 없습니다."),
    "R70": ("유닛 시야 오버레이", "맵을 전장의 안개로 덮고 유닛이 볼 수 있는 곳만 보이게 합니다. 오버레이 카드의 목록에서 "
                            "플레이어를 고릅니다: 모든 플레이어(기본) 또는 한 플레이어."),
    "R69": ("맵마다 표시 옵션", "맵마다 표시 카드의 오버레이, 격자, 맵 내용을 따로 가집니다. 한 맵에서 바꿔도 열린 다른 맵은 "
                            "그대로이고, 맵을 다시 열면 그 맵의 표시 그대로 열립니다(맵 파일이 아니라 StarDraft 2에 저장)."),
    "R68": ("타일 목록에서 가운데 버튼", "맵에서처럼 가운데 버튼을 누른 채로 타일 목록을 움직입니다. 프로그램 옵션의 "
                                  "가운데 버튼 누르기 설정에 따라 타일이 마우스를 따라가거나(맵 끌기) 마우스 쪽으로 움직입니다(맵 이동)."),
    "R67": ("옮긴 지형 자리의 땅", "지형을 옮기면 빈 자리를 빈 타일(검은색) 대신 타일셋의 기본 땅(대부분 흙)으로 채웁니다. "
                              "옵션으로 빈 타일을 그대로 둘 수 있습니다."),
    "R66": ("사용자 지형 내보내기와 가져오기", "사용자 지형을 .scterrain 파일로 내보내 공유하고, 다른 맵 제작자의 파일을 가져옵니다. "
                                    "가져오기는 타일과 이름으로 중복을 찾아, 건너뛰기, 이름 바꾸기, 바꾸기를 제안합니다."),
    "R36": ("클릭할 수 있는 빌드 오류", "로그의 빌드 오류를 클릭하면 트리거 작업 공간에서 그 트리거와 블록이 열립니다."),
    "R39": ("맵 그래픽으로 보는 타일", "타일 목록이 각 타일을 맵의 그래픽(HD, SD, Carbot)으로 보여 줍니다."),
    "R8": ("미리 배치된 유닛의 그래픽", "미리 배치된 유닛이 맵의 데이터 편집에 따른 그래픽으로 표시됩니다."),
    "R2": ("지형 렌더링 정확도", "모든 타일셋이 HD, SD, Carbot에서 게임과 똑같이 보입니다."),
    "R50": ("더 많은 EUD 트리거 블록", "자주 쓰는 맵 작업을 위한 블록: 화면 중앙 맞추기, 건물 대기열, 애니메이션 재생, "
                                     "스프라이트 배치, 스프라이트 효과."),
    "R37": ("지형 장식 도구", "지형에 장식물과 장식을 놓는 도구. 예를 들어 맞는 곳에만 장식물을 뿌리는 장식물 스프레이."),
    "R40": ("떠 있는 팔레트", "각 팔레트(지형, 타일, 유닛, 장식물, 스프라이트)를 떠 있는 창으로 엽니다. 여러 개를 함께 열고 "
                            "각각 다른 필터를 쓸 수 있습니다."),
    "R38": ("검사기 문서", "EUD·디싱크 검사마다 도움말이 있습니다: 규칙, 예시, 검사가 찾지 못하는 것. 트리거 작업 공간의 각 "
                         "표시에서 도움말로 연결됩니다."),
    "R56": ("서명된 프로그램", "StarDraft 2에 코드 서명 인증서가 있어 Windows와 백신 프로그램이 신뢰합니다."),
    "R55": ("겹쳐 놓은 유닛", "SCMDraft 2처럼 유닛을 서로 겹쳐 놓고, 커서 아래의 모든 유닛 목록을 봅니다."),
    "R54": ("내장 도움말 문서", "StarDraft 2 사이드바의 도움말 문서로, 웹사이트에도 있습니다. 문서마다 피드백 버튼이 있고 "
                               "출처를 밝힙니다. 첫 문서들은 EUD Book의 항목을 설명합니다."),
    "R33": ("유닛 사거리 오버레이", "선택한 유닛의 무기 사거리, 시야, 탐지 범위, 사이오닉 영역을 맵에 표시합니다."),
    "R34": ("지형 플래그 오버레이", "어느 지형을 걸을 수 있는지, 얼마나 높은지, 어느 지형이 엄폐를 주거나 시야를 막는지 맵에 "
                                 "표시합니다."),
    "R32": ("전장의 안개 미리보기", "플레이어를 선택하면 게임을 시작할 때 그 플레이어의 전장의 안개를 볼 수 있습니다."),
    "R53": ("카메라 제어", "플레이어의 카메라를 움직이는 트리거 블록: 로케이션이나 유닛에 화면 중앙 맞추기, 유닛 따라가기, "
                         "화면 이동, 화면 흔들기."),
    "R58": ("EUD 지형 정보", "로케이션이나 지점에 있는 지형 타일을 읽는 트리거 블록."),
    "R59": ("클래식 트리거 정리", "클래식 트리거를 정리하는 도구: 빠른 찾기, 검색, 그리고 트리거를 그룹으로 나누는 주석."),
    "R60": ("트리거 검색", "트리거 작업 공간과 클래식 트리거 페이지의 검색 팝업. 텍스트나 주석에 검색어가 있는 트리거, 조건, 액션, 블록을 보여 주고, 하나를 고르면 그 위치로 바로 이동합니다."),
    "R61": ("빠른 추가", "트리거 작업 공간이나 클래식 트리거 페이지에서 Q를 누르면 검색창이 열리고, 고른 블록·조건·액션이 선택한 항목 뒤에 들어갑니다."),
    "R62": ("트리거 주석", "트리거 작업 공간과 클래식 트리거 페이지에서 주석을 빠르게 씁니다. 각 트리거의 머리글에 주석이 있습니다: 클릭하고 입력하세요. 트리거 작업 공간에서는 액션 사이에 주석 줄을 넣을 수도 있습니다. 검색(R60)이 주석을 찾습니다."),
    "R14": ("정확한 타이머", "긴 게임에서도 정확한 \"N초 후\"와 \"N초마다\" 블록."),
    "R63": ("더 많은 EUD 블록", "그리기, 큐와 덱(메서드와 반복 포함), 바이트 리더와 라이터 블록."),
    "R23": ("트리거 일괄 생성", "클래식 트리거에서 플레이어, 로케이션, 유닛 종류마다 반복하는 액션 블록(\"...의 각 유닛마다\")을 만들고, 블록 안에 블록을 넣을 수 있습니다."),
    "R25": ("캠페인 프로젝트", "캠페인의 모든 맵을 순서대로 프로젝트 하나에 둡니다."),
    "R35": ("길찾기 영역 오버레이", "유닛이 길을 찾을 때 쓰는 영역을 보여 줍니다. 유닛이 왜 그 길로 가거나 막히는지 알 수 "
                                 "있습니다."),
    "R31": ("리플레이 미리보기", "컴퓨터 플레이어로 맵의 리플레이를 만들어 스타크래프트에서 봅니다."),
    "R42": ("scmscx.com에서 맵 가져오기", "[scmscx.com](https://scmscx.com)에서 맵을 찾아 StarDraft 2에서 엽니다."),
    "R49": ("새로워진 지형 생성", "웨이브 함수 붕괴(wave function collapse) 같은 제약 기반 방법으로 맵을 생성합니다: 지형 "
                               "규칙을 정하면 그 규칙을 따르는 맵이 나옵니다."),
    "R51": ("고급 EUD 기능", "큐와 덱(메서드와 반복문 포함), 바이트 읽기·쓰기, 채팅 명령을 위한 텍스트 비교·검색, 텍스트를 "
                           "숫자로 바꾸기, 그리기, 배경 음악을 위한 블록."),
    "R52": ("호환 가져오기 계층", "다른 맵·EUD 에디터의 프로젝트(EUD Editor 2, EUD Editor 3, euddraft 프로젝트 등)를 "
                                  "StarDraft 2 프로젝트로 가져옵니다."),
    "R57": ("사용자 지정 단축키", "StarDraft 2의 단축키를 바꾸는 메뉴."),
    "R26": ("리마스터 모드 지원", "스타크래프트: 리마스터 모드(MPQ 또는 폴더)를 게임 파일 위에 불러와 맵을 만듭니다."),
    "R41": ("게임 시뮬레이션", "스타크래프트 없이 StarDraft 2에서 게임을 시뮬레이션합니다. 유닛을 움직이고 정지나 공격을 "
                             "명령해 전투에서 누가 이기는지 봅니다. 자원, 인구수, 유닛 수가 시간에 따라 바뀌는 것을 "
                             "각 이벤트와 그 시간의 기록과 함께 봅니다."),
    "R65": ("맵 기록과 버전", "맵 속성의 백업 옵션을 켜면 맵의 모든 변경이 맵 파일에 저장됩니다. 타임머신처럼 원하는 "
                           "시점으로 되돌리고, 이름을 붙인 버전을 하나씩 또는 한꺼번에 내보냅니다."),
    "R64": ("시뮬레이션 명령과 타임라인", "시뮬레이션된 유닛에게 직접 명령(이동, 정지, 공격)을 내리고, 자원, 인구수, 유닛 수가 "
                                       "시간에 따라 바뀌는 것을 각 이벤트와 그 시간의 기록과 함께 봅니다."),
    "R45": ("맵 게시", "StarDraft 2에서 [scmscx.com](https://scmscx.com)에 맵을 올립니다."),
    "R46": ("1.16.1 모드 지원", "[Cosmonarchy](https://cosmonarchy.com/) 같은 스타크래프트 1.16.1 모드를 불러와 맵을 "
                              "만듭니다."),
    "R47": ("버전 기록", "맵이나 프로젝트의 두 버전을 비교하고 변경 사항을 합칩니다."),
    "R48": ("맵 템플릿", "디펜스 맵이나 RPG 같은 템플릿에서 레이아웃과 트리거가 갖춰진 맵을 시작합니다."),
    "R43": ("공동 편집", "두 명 이상이 같은 맵을 동시에 편집합니다."),
    "R28": ("macOS 버전", "macOS용 StarDraft 2."),
    "R29": ("Linux 버전", "Linux용 StarDraft 2."),
}


def parse(text):
    """The items, and the sentence under each section heading."""
    items, intros, bucket = [], {}, None
    for block in re.split(r"\n(?=## |- \[)", text):
        h = re.match(r"## (\w+)(.*)", block, re.S)
        if h:
            bucket = h.group(1)
            intros[bucket] = " ".join(h.group(2).split())
            continue
        m = re.match(r"- \[ \] \*\*(R\d+) (.+?)\.?\*\*(.*)\n((?:  \S.*\n?)+)", block)
        if not m or bucket not in BUCKETS:  # done items ("- [x]") are not shown
            continue
        tag = re.sub(r"^\s*\*Tag:\*\s*", "", m.group(3)).strip().rstrip(".")
        tags = [x.strip() for x in tag.split(",") if x.strip()]
        items.append({"id": m.group(1), "title": m.group(2), "text": " ".join(m.group(4).split()),
                      "bucket": bucket, "tags": tags})
    return items, intros


# Icons that only the website uses, in the style of the UI icons (16 px box, lines of weight 1 on .5).
_LINE = 'fill="none" stroke="#fff" stroke-width="1" stroke-linecap="round" stroke-linejoin="round"'
SITE_ICONS = {
    "flag": f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16" width="16" height="16">'
            f'<path d="M3.5 1.5V14.5" {_LINE}/><path d="M3.5 2.5H13L10.5 5.5L13 8.5H3.5" {_LINE}/></svg>',
    "molecule": f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 16 16" width="16" height="16">'
                f'<circle cx="8" cy="4" r="2" {_LINE}/><circle cx="4" cy="12" r="2" {_LINE}/>'
                f'<circle cx="12" cy="12" r="2" {_LINE}/>'
                f'<path d="M7.1 5.8L4.9 10.2M8.9 5.8L11.1 10.2M6 12H10" {_LINE}/></svg>',
}


def icon(name):
    """A UI icon (assets/icons, or SITE_ICONS) as inline SVG in the text colour."""
    svg = SITE_ICONS.get(name) or (ICONS / f"{name}.svg").read_text(encoding="utf-8")
    svg = svg.replace('<rect width="16" height="16" fill="#000"/>', "").replace("#fff", "currentColor")
    return svg.replace('width="16" height="16"', 'class="icon" overflow="visible" aria-hidden="true"', 1)


def inline(s):
    s = html.escape(s, quote=False)
    s = re.sub(r"\[(.+?)\]\((https://[^)\s]+)\)", r'<a href="\2">\1</a>', s)
    s = re.sub(r"\*\*(.+?)\*\*", r"<strong>\1</strong>", s)
    return re.sub(r"\*(.+?)\*", r"<em>\1</em>", s)


def item_html(i):
    rid = f'R{int(i["id"][1:]):04}'  # R36 shows as R0036
    anchor = rid.lower()
    # The last line: the id, which links to the item (to copy a link to it), then the tags.
    meta = " · ".join([f'<a class="rid" href="#{anchor}" title="{EN["link"]}" data-i18n-title="link">#{rid}</a>'] +
                      [f'<span data-i18n="tag.{tag}">{html.escape(tag)}</span>' for tag in i["tags"]])
    k = i["id"]
    return (f'        <li class="item" id="{anchor}"><h4 data-i18n="{k}.t">{inline(i["title"])}</h4>'
            f'<p data-i18n="{k}.p">{inline(i["text"])}</p><p class="who">{meta}</p></li>')


def korean(items):
    """The Korean of each data-i18n key in the page (inline Markdown already made HTML)."""
    ko = dict(KO, **{f"of{k}": KO["of"].format(k=k, n=10) for k in range(1, 11)})
    for pid, (n, text) in KO_PERSONAS.items():
        ko[f"persona.{pid}.n"], ko[f"persona.{pid}.t"] = html.escape(n), html.escape(text)
    for name, text in KO_INTROS.items():
        ko[f"intro.{name}"] = inline(text)
    for tag, text in KO_TAGS.items():
        ko[f"tag.{tag}"] = html.escape(text)
    for i in items:
        if i["id"] in KO_ROADMAP:
            title, text = KO_ROADMAP[i["id"]]
            ko[i["id"] + ".t"], ko[i["id"] + ".p"] = inline(title), inline(text)
    return ko


def build(items, intros):
    L = dict(EN, **{f"of{k}": EN["of"].format(k=k, n=10) for k in range(1, 11)})
    personas = "\n".join(
        f'      <div class="persona{" soon" if pid == "mod" else ""}"><span class="tile">{icon(ic)}</span>'
        f'<h3 data-i18n="persona.{pid}.n">{html.escape(n)}</h3><p data-i18n="persona.{pid}.t">{html.escape(text)}</p>'
        f'{"<p class=badge data-i18n=soon>" + L["soon"] + "</p>" if pid == "mod" else ""}</div>'
        for pid, n, ic, text in PERSONAS)
    buckets = []
    for name in (b for b in BUCKETS if b in intros):  # a section that ROADMAP.md does not have is not shown
        cards = "\n".join(item_html(i) for i in items if i["bucket"] == name)
        body = (f'<ul class="items">\n{cards}\n      </ul>' if cards
                else f'<p class="empty" data-i18n="empty">{L["empty"]}</p>')
        intro = f'<p data-i18n="intro.{name}">{inline(intros[name])}</p>' if intros.get(name) else ""
        buckets.append(f'      <div class="bucket" id="{name.lower()}">\n        <div class="rail">'
                       f'<h3 data-i18n="{name}">{L[name]}</h3>{intro}</div>\n      {body}\n      </div>')
    ko_json = json.dumps(korean(items), ensure_ascii=False, indent=1).replace("</", "<\\/")
    page = TEMPLATE.format(personas=personas, buckets="\n".join(buckets), repo=REPO, discord=DISCORD, feedback=FEEDBACK, site=SITE,
                           video=VIDEO, i_select=icon("select"), i_feedback=icon("feedback"), i_issue=icon("issue"), L=L,
                           ko_json=ko_json, mac_label=json.dumps(EN["download.mac"]), linux_label=json.dumps(EN["download.linux"]))
    return new_tab(page)


def new_tab(page):
    """Links to other sites open in a new tab (also those in the Korean texts, where the quotes are escaped). The
    download button does not: it starts a download."""
    def tag(m):
        a = m.group(0)
        if 'id="download"' in a or "target=" in a:
            return a
        q = '\\"' if '\\"' in a else '"'
        return a[:-1] + f" target={q}_blank{q} rel={q}noopener{q}>"
    return re.sub(r'<a [^>]*href=\\?"https?://[^>]*>', tag, page)


TEMPLATE = """<!doctype html>
<!-- Generated by website/build.py from docs/project/ROADMAP.md; Korean from the KO tables in build.py. Do not edit. -->
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>StarDraft 2</title>
<meta name="description" content="{L[description]}" data-i18n-content="description">
<meta name="color-scheme" content="dark">
<meta property="og:type" content="website">
<meta property="og:site_name" content="StarDraft 2">
<meta property="og:title" content="StarDraft 2">
<meta property="og:description" content="{L[description]}">
<meta property="og:url" content="{site}">
<meta property="og:image" content="{site}assets/social.jpg">
<meta property="og:image:width" content="1200">
<meta property="og:image:height" content="800">
<meta property="og:image:alt" content="{L[alt1]}">
<meta name="twitter:card" content="summary_large_image">
<link rel="icon" type="image/png" sizes="32x32" href="assets/app-32.png">
<link rel="preconnect" href="https://fonts.googleapis.com">
<link rel="preconnect" href="https://fonts.gstatic.com" crossorigin>
<link rel="stylesheet" href="https://fonts.googleapis.com/css2?family=Chakra+Petch:wght@500;600&family=IBM+Plex+Mono:wght@400;500&family=IBM+Plex+Sans:wght@400;500;600&family=Noto+Sans+KR:wght@400;500;600&display=swap">
<style>
:root {{
  --bg: #0c0e11; --raise: #13161a; --line: #252a31; --grid: rgba(92, 224, 150, 0.06);
  --text: #e9e5dc; --muted: #8e939b; --accent: #5ce096; --on-accent: #04130a;
  --display: "Chakra Petch", "Noto Sans KR", system-ui, sans-serif;
  --sans: "IBM Plex Sans", "Noto Sans KR", system-ui, sans-serif;
  --mono: "IBM Plex Mono", ui-monospace, Consolas, monospace;
}}
* {{ box-sizing: border-box; }}
html {{ scroll-behavior: smooth; }}
body {{ margin: 0; background: var(--bg); color: var(--text); font: 16px/1.6 var(--sans);
       -webkit-font-smoothing: antialiased; }}
.wrap {{ max-width: 1280px; margin: 0 auto; padding: 0 16px; }}
@media (min-width: 700px) {{ .wrap {{ padding: 0 32px; }} }}
a {{ color: inherit; text-decoration: underline; text-underline-offset: 2px; }}
h1, h2, h3 {{ font-family: var(--display); font-weight: 600; letter-spacing: 0.01em; }}
.icon {{ width: 24px; height: 24px; color: var(--accent); display: block; flex: none; }}

/* Hero on a faint 32 px tile grid, the size of one map tile. */
header {{ position: relative; padding: 96px 0 104px; border-bottom: 1px solid var(--line); }}
header::before {{ content: ""; position: absolute; inset: 0; pointer-events: none;
  background-image: linear-gradient(var(--grid) 1px, transparent 1px),
                    linear-gradient(90deg, var(--grid) 1px, transparent 1px);
  background-size: 32px 32px; background-position: -1px -1px;
  -webkit-mask-image: linear-gradient(#000 40%, transparent);
          mask-image: linear-gradient(#000 40%, transparent); }}
.langs {{ position: absolute; top: 24px; left: 0; right: 0; text-align: right; font: 0.75rem var(--mono);
         color: var(--muted); z-index: 1; }}
.langs button {{ font: inherit; color: var(--muted); background: none; border: 0; padding: 4px; cursor: pointer; }}
.langs button:hover, .langs button[aria-pressed="true"], .langs a:hover {{ color: var(--text); }}
.langs a {{ display: inline-block; padding: 4px; text-decoration: none; }}
.hero {{ position: relative; display: grid; gap: 48px 64px; align-items: center; }}
@media (min-width: 1000px) {{ .hero {{ grid-template-columns: 5fr 6fr; }} }}
.shot {{ display: block; width: 100%; height: auto; border: 1px solid var(--line);
        box-shadow: 0 24px 64px rgba(0, 0, 0, 0.5); }}
.slides {{ display: flex; overflow-x: auto; scroll-snap-type: x mandatory; scrollbar-width: none; outline: none; }}
.slides::-webkit-scrollbar {{ display: none; }}
.carousel {{ position: relative; min-width: 0; }}
.slide {{ flex: 0 0 100%; scroll-snap-align: start; margin: 0; padding: 1px; }}
.slide .shot {{ aspect-ratio: 3 / 2; object-fit: cover; object-position: left top; box-shadow: none; cursor: zoom-in; }}
/* While the carousel plays, a faint ring around the next arrow fills up; when it closes, the next slide shows. */
.controls .arrow {{ position: relative; }}
.ring {{ position: absolute; inset: 6px; width: 28px; height: 28px; transform: rotate(-90deg); pointer-events: none; }}
.ring circle {{ fill: none; stroke: var(--muted); stroke-width: 1; opacity: 0; stroke-dasharray: 84.82;
               stroke-dashoffset: 84.82; }}
.ring.run circle {{ opacity: 0.55; animation: ring 6s linear forwards; }}
.carousel:hover .ring.run circle {{ animation-play-state: paused; }}
@keyframes ring {{ to {{ stroke-dashoffset: 0; }} }}
.slide figcaption {{ margin-top: 12px; padding-right: 96px; font: 0.78rem/40px var(--mono); color: var(--muted);
                    white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }}
@media (max-width: 599px) {{ .slide figcaption {{ padding-right: 0; }}
  .carousel .controls {{ position: static; justify-content: center; margin-top: 4px; }} }}
.controls {{ position: absolute; right: 0; bottom: 0; display: flex; align-items: center; gap: 2px; }}
.controls button {{ display: flex; align-items: center; justify-content: center; width: 40px; height: 40px;
                   padding: 0; background: none; border: 0; cursor: pointer; color: var(--muted); }}
.controls button:hover {{ color: var(--text); }}
.controls button:focus-visible {{ outline: 1px solid var(--muted); }}

/* The large view: one screenshot, whole, over the dimmed page, with the same caption and arrows. */
.lightbox {{ width: 100vw; height: 100vh; max-width: none; max-height: none; margin: 0; padding: 32px; border: 0;
            background: transparent; color: var(--text); }}
.lightbox[open] {{ display: flex; flex-direction: column; align-items: center; justify-content: center; }}
.lightbox::backdrop {{ background: rgba(6, 7, 9, 0.88); backdrop-filter: blur(2px); }}
.lightbox img {{ display: block; max-width: min(1600px, 100%); max-height: calc(100vh - 140px); width: auto; height: auto;
                border: 1px solid var(--line); box-shadow: 0 24px 80px rgba(0, 0, 0, 0.6); cursor: zoom-out; }}
.lightbox .frame {{ display: flex; flex-direction: column; max-width: 100%; }}
.lightbox:focus {{ outline: none; }}
.lightbox .bar {{ display: flex; align-items: center; gap: 16px; margin-top: 12px; }}
.lightbox .bar p {{ flex: 1; margin: 0; font: 0.8rem/40px var(--mono); color: var(--muted); }}
.lightbox .controls {{ position: static; }}

h1 {{ font-size: clamp(2.6rem, 5vw, 3.8rem); line-height: 1; margin: 0 0 28px; white-space: nowrap;
      display: flex; align-items: center; gap: 0.3em; }}
h1 img {{ width: 1.05em; height: 1.05em; filter: drop-shadow(0 0 24px rgba(92, 224, 150, 0.25)); }}
.lede {{ font-size: clamp(1.2rem, 2.4vw, 1.5rem); line-height: 1.45; color: var(--text); max-width: 32em;
        margin: 0 0 16px; }}
.heritage {{ color: var(--muted); max-width: 40em; margin: 0 0 36px; }}
.actions {{ display: flex; flex-wrap: wrap; gap: 12px; }}
.btn {{ display: inline-block; padding: 12px 20px; text-decoration: none; font-weight: 600; font-size: 0.95rem;
       border: 1px solid var(--line); color: var(--text); background: var(--raise); border-radius: 2px; }}
.btn:hover {{ border-color: var(--muted); }}
.btn.primary {{ background: var(--accent); border-color: var(--accent); color: var(--on-accent); }}
.btn.primary:hover {{ filter: brightness(1.08); }}
.note {{ margin: 16px 0 0; font: 0.8rem var(--mono); color: var(--muted); letter-spacing: 0.02em; }}
.note.release + .note {{ margin-top: 6px; }}
.note.release a {{ color: var(--muted); }}
.note.release a:hover {{ color: var(--text); }}
#version:not(:empty)::after {{ content: " · "; }}
.video {{ position: relative; aspect-ratio: 16 / 9; background: #000; border: 1px solid var(--line); }}
.video::after {{ content: ""; position: absolute; inset: -6px; border: 1px solid var(--grid); pointer-events: none; }}
.video iframe {{ position: absolute; inset: 0; width: 100%; height: 100%; border: 0; }}

section {{ padding: 72px 0; border-bottom: 1px solid var(--line); }}
h2 {{ font-size: clamp(1.8rem, 4vw, 2.4rem); line-height: 1.1; margin: 0 0 40px; }}
.sub {{ margin: -28px 0 40px; color: var(--muted); }}

/* One panel cut into four cells by hairlines (the grid's 1 px gaps show the line colour). */
.personas {{ display: grid; gap: 1px; background: var(--line); border: 1px solid var(--line);
            grid-template-columns: repeat(auto-fit, minmax(min(100%, 240px), 1fr)); }}
.persona {{ background: var(--bg); padding: 28px 28px 32px; display: flex; flex-direction: column;
           transition: background 0.2s; }}
.persona:hover {{ background: var(--raise); }}
.persona .tile {{ display: block; margin-bottom: 40px; }}
.persona .icon {{ width: 26px; height: 26px; }}
.persona h3 {{ font-size: 1.15rem; margin: 0 0 8px; }}
.persona p {{ margin: 0; color: var(--muted); font-size: 0.95rem; }}
.persona.soon .icon {{ color: var(--muted); }}
.persona .badge {{ margin-top: auto; padding-top: 16px; color: var(--muted); font: 500 0.7rem var(--mono); text-transform: uppercase; letter-spacing: 0.08em; }}

.bucket {{ display: grid; gap: 16px 48px; padding: 40px 0; border-top: 1px solid var(--line); }}
.bucket:last-child {{ padding-bottom: 0; }}
@media (min-width: 860px) {{ .bucket {{ grid-template-columns: 200px 1fr; }}
  .rail {{ position: sticky; top: 24px; align-self: start; }} }}
.rail h3 {{ font-size: 2rem; line-height: 1; margin: 0 0 10px; }}
.rail p {{ margin: 0; color: var(--muted); font-size: 0.9rem; max-width: 24em; }}
.items {{ list-style: none; margin: 0; padding: 0; display: grid; gap: 32px 40px;
         grid-template-columns: repeat(auto-fill, minmax(min(100%, 300px), 1fr)); }}
.item {{ border-top: 1px solid var(--line); padding-top: 14px; scroll-margin-top: 24px; }}
.item:target {{ border-top-color: var(--accent); }}
.rid {{ color: var(--muted); text-decoration: none; }}
.rid:hover {{ color: var(--text); text-decoration: underline; }}
.item h4 {{ font-size: 1rem; font-weight: 600; margin: 0 0 6px; }}
.item p {{ margin: 0; font-size: 0.9rem; color: var(--muted); }}
.item .who {{ margin-top: 10px; font: 0.72rem var(--mono); text-transform: uppercase; letter-spacing: 0.06em; }}
.empty {{ margin: 0; color: var(--muted); font: 0.85rem var(--mono); align-self: center; }}

.ways {{ display: grid; gap: 32px 40px; grid-template-columns: repeat(auto-fit, minmax(min(100%, 260px), 1fr)); }}
.way {{ border-top: 1px solid var(--line); padding-top: 14px; }}
.way h3 {{ font: 500 0.75rem var(--mono); text-transform: uppercase; letter-spacing: 0.1em; color: var(--accent);
          margin: 0 0 6px; display: flex; align-items: center; gap: 10px; }}
.way .icon {{ width: 20px; height: 20px; }}
.way p {{ margin: 0; color: var(--muted); }}

footer {{ padding: 32px 0 56px; font: 0.8rem var(--mono); color: var(--muted); }}
footer a {{ color: var(--muted); margin-right: 20px; }}
footer a:hover {{ color: var(--text); }}
footer .thanks {{ margin: 0 0 20px; line-height: 1.6; }}
footer .thanks a {{ margin: 0; text-decoration: underline; text-underline-offset: 3px; }}

/* Phones: less empty space, full-width buttons, captions that wrap, larger tap targets. */
@media (max-width: 599px) {{
  header {{ padding: 64px 0 48px; }}
  .langs {{ top: 12px; }}
  .langs button, .langs a {{ padding: 10px 8px; }}
  .hero {{ gap: 32px; }}
  h1 {{ margin-bottom: 20px; }}
  .heritage {{ margin-bottom: 28px; }}
  .actions .btn {{ flex: 1 1 100%; text-align: center; padding: 14px 20px; }}
  .slide figcaption {{ white-space: normal; line-height: 1.5; margin-top: 10px; }}
  .carousel .controls {{ margin-top: 0; }}
  .controls button {{ width: 48px; height: 48px; }}
  .ring {{ inset: 10px; }}
  section {{ padding: 48px 0; }}
  h2 {{ margin-bottom: 28px; }}
  .sub {{ margin: -16px 0 28px; }}
  .persona {{ padding: 20px 20px 24px; }}
  .persona .tile {{ margin-bottom: 16px; }}
  .bucket {{ padding: 32px 0; }}
  .items {{ gap: 24px; }}
  .ways {{ gap: 24px; }}
  footer a {{ display: inline-block; padding: 6px 0; margin-right: 18px; }}
  footer .thanks a {{ display: inline; padding: 0; }}
}}
</style>
</head>
<body>
<header>
  <nav class="wrap langs"><a href="help/"><span data-i18n="help">{L[help]}</span></a> &middot; <button data-lang="en" aria-pressed="true">EN</button> | <button data-lang="ko" aria-pressed="false">KR</button></nav>
  <div class="wrap hero">
    <div>
    <h1><img src="assets/app-256.png" alt="">StarDraft 2</h1>
    <p class="lede"><span data-i18n="lede">{L[lede]}</span></p>
    <p class="heritage"><span data-i18n="heritage">{L[heritage]}</span></p>
    <div class="actions">
      <a class="btn primary" id="download" href="{repo}/releases/latest"><span data-i18n="download">{L[download]}</span></a>
      <a class="btn" href="{discord}"><span data-i18n="discord">{L[discord]}</span></a>
    </div>
    <p class="note release"><a href="{repo}/blob/master/docs/user/CHANGELOG.md"><span id="version"></span><span data-i18n="changelog">{L[changelog]}</span></a></p>
    <p class="note release"><a href="{repo}/releases/latest"><span data-i18n="builds">{L[builds]}</span></a></p>
    </div>
    <div class="carousel">
      <div class="slides" id="slides" tabindex="0" aria-label="{L[shots]}" data-i18n-aria-label="shots">
        <figure class="slide" aria-label="{L[of1]}" data-i18n-aria-label="of1">
          <img class="shot" src="assets/shots/map.webp" width="1890" height="1260"
            alt="{L[alt1]}" data-i18n-alt="alt1">
          <figcaption><span data-i18n="cap1">{L[cap1]}</span> &middot; <a href="https://scmscx.com/map/hksRyYbr">Crescent Dyne</a></figcaption>
        </figure>
        <figure class="slide" aria-label="{L[of2]}" data-i18n-aria-label="of2">
          <img class="shot" src="assets/shots/quick.webp" width="1890" height="1260" loading="lazy"
            alt="{L[alt2]}" data-i18n-alt="alt2">
          <figcaption><span data-i18n="cap2">{L[cap2]}</span> &middot; <a href="https://scmscx.com/map/3pV5r4BV">Cave Wars</a></figcaption>
        </figure>
        <figure class="slide" aria-label="{L[of3]}" data-i18n-aria-label="of3">
          <img class="shot" src="assets/shots/generate.webp" width="1890" height="1260" loading="lazy"
            alt="{L[alt3]}" data-i18n-alt="alt3">
          <figcaption><span data-i18n="cap3">{L[cap3]}</span></figcaption>
        </figure>
        <figure class="slide" aria-label="{L[of4]}" data-i18n-aria-label="of4">
          <img class="shot" src="assets/shots/triggers.webp" width="1890" height="1260" loading="lazy"
            alt="{L[alt4]}" data-i18n-alt="alt4">
          <figcaption><span data-i18n="cap4">{L[cap4]}</span></figcaption>
        </figure>
        <figure class="slide" aria-label="{L[of5]}" data-i18n-aria-label="of5">
          <img class="shot" src="assets/shots/data.webp" width="1890" height="1260" loading="lazy"
            alt="{L[alt5]}" data-i18n-alt="alt5">
          <figcaption><span data-i18n="cap5">{L[cap5]}</span></figcaption>
        </figure>
        <figure class="slide" aria-label="{L[of6]}" data-i18n-aria-label="of6">
          <img class="shot" src="assets/shots/weapons.webp" width="1890" height="1260" loading="lazy"
            alt="{L[alt6]}" data-i18n-alt="alt6">
          <figcaption><span data-i18n="cap6">{L[cap6]}</span></figcaption>
        </figure>
        <figure class="slide" aria-label="{L[of7]}" data-i18n-aria-label="of7">
          <img class="shot" src="assets/shots/buttons.webp" width="1890" height="1260" loading="lazy"
            alt="{L[alt7]}" data-i18n-alt="alt7">
          <figcaption><span data-i18n="cap7">{L[cap7]}</span></figcaption>
        </figure>
        <figure class="slide" aria-label="{L[of8]}" data-i18n-aria-label="of8">
          <img class="shot" src="assets/shots/images.webp" width="1890" height="1260" loading="lazy"
            alt="{L[alt8]}" data-i18n-alt="alt8">
          <figcaption><span data-i18n="cap8">{L[cap8]}</span></figcaption>
        </figure>
        <figure class="slide" aria-label="{L[of9]}" data-i18n-aria-label="of9">
          <img class="shot" src="assets/shots/briefing.webp" width="1890" height="1260" loading="lazy"
            alt="{L[alt9]}" data-i18n-alt="alt9">
          <figcaption><span data-i18n="cap9">{L[cap9]}</span> &middot; <a href="https://staredit.net/topic/18491/">Underdogs</a></figcaption>
        </figure>
        <figure class="slide" aria-label="{L[of10]}" data-i18n-aria-label="of10">
          <img class="shot" src="assets/shots/korean.webp" width="1890" height="1260" loading="lazy"
            alt="{L[alt10]}" data-i18n-alt="alt10">
          <figcaption><span data-i18n="cap10">{L[cap10]}</span></figcaption>
        </figure>
      </div>
      <div class="controls">
        <button class="arrow" data-step="-1" aria-label="{L[prev]}" data-i18n-aria-label="prev"><svg viewBox="0 0 16 16" width="16" height="16" aria-hidden="true"><path d="M10 3L5 8L10 13" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"/></svg></button>
        <button class="arrow" data-step="1" aria-label="{L[next]}" data-i18n-aria-label="next"><svg viewBox="0 0 16 16" width="16" height="16" aria-hidden="true"><path d="M6 3L11 8L6 13" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"/></svg><svg class="ring" viewBox="0 0 28 28" aria-hidden="true"><circle cx="14" cy="14" r="13.5"/></svg></button>
      </div>
    </div>
  </div>
</header>

<section>
  <div class="wrap">
    <h2><span data-i18n="who">{L[who]}</span></h2>
    <div class="personas">
{personas}
    </div>
  </div>
</section>

<section id="video">
  <div class="wrap">
    <div class="video">
      <iframe src="https://www.youtube-nocookie.com/embed/{video}" title="{L[video]}" data-i18n-title="video" loading="lazy"
        referrerpolicy="strict-origin-when-cross-origin"
        allow="accelerometer; encrypted-media; gyroscope; picture-in-picture; fullscreen" allowfullscreen></iframe>
    </div>
  </div>
</section>

<section id="roadmap">
  <div class="wrap">
    <h2><span data-i18n="roadmap">{L[roadmap]}</span></h2>
    <p class="sub"><span data-i18n="sourced">{L[sourced]}</span></p>
    <div class="buckets">
{buckets}
    </div>
  </div>
</section>

<section id="feedback">
  <div class="wrap">
    <h2><span data-i18n="feedback">{L[feedback]}</span></h2>
    <div class="ways">
      <div class="way"><h3>{i_select}<span data-i18n="way1">{L[way1]}</span></h3><p><span data-i18n="way1text">{L[way1text]}</span></p></div>
      <div class="way"><h3>{i_feedback}<span data-i18n="way2">{L[way2]}</span></h3><p><span data-i18n="way2text">{L[way2text]}</span></p></div>
      <div class="way"><h3>{i_issue}<span data-i18n="way3">{L[way3]}</span></h3><p><span data-i18n="way3text">{L[way3text]}</span></p></div>
    </div>
  </div>
</section>

<footer>
  <div class="wrap">
    <p class="thanks"><span data-i18n="thanks">{L[thanks]}</span></p>
    <p class="thanks"><span data-i18n="notice">{L[notice]}</span></p>
    <a href="{repo}">GitHub</a><a href="{repo}/blob/master/docs/user/CHANGELOG.md"><span data-i18n="changelog">{L[changelog]}</span></a><a href="help/"><span data-i18n="help">{L[help]}</span></a><a href="{discord}">Discord</a><a href="{repo}/issues"><span data-i18n="report">{L[report]}</span></a><a href="privacy.html"><span data-i18n="privacy">{L[privacy]}</span></a>
  </div>
</footer>
<dialog class="lightbox" id="lightbox" aria-label="{L[shot]}" data-i18n-aria-label="shot" tabindex="-1">
  <div class="frame">
  <img id="lb-img" src="" alt="">
  <div class="bar">
    <p id="lb-cap"></p>
    <div class="controls">
      <button class="arrow" data-step="-1" aria-label="{L[prev]}" data-i18n-aria-label="prev"><svg viewBox="0 0 16 16" width="16" height="16" aria-hidden="true"><path d="M10 3L5 8L10 13" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"/></svg></button>
      <button class="arrow" data-step="1" aria-label="{L[next]}" data-i18n-aria-label="next"><svg viewBox="0 0 16 16" width="16" height="16" aria-hidden="true"><path d="M6 3L11 8L6 13" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"/></svg></button>
      <button class="close" aria-label="{L[close]}" data-i18n-aria-label="close"><svg viewBox="0 0 16 16" width="16" height="16" aria-hidden="true"><path d="M4 4L12 12M12 4L4 12" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round"/></svg></button>
    </div>
  </div>
  </div>
</dialog>
<script>
// The viewer's system: the download button names it and gets its file (below). Before the language part, which keeps
// the button's key and English text as they are now.
const SYSTEM = (() => {{
  const p = ((navigator.userAgentData && navigator.userAgentData.platform) || navigator.platform || navigator.userAgent || "").toLowerCase();
  if (/iphone|ipad|android/.test(navigator.userAgent.toLowerCase())) return "win";
  return p.includes("mac") ? "mac" : p.includes("linux") ? "linux" : "win";
}})();
if (SYSTEM !== "win") {{
  const label = document.querySelector("#download [data-i18n]");
  label.dataset.i18n = "download." + SYSTEM;
  label.textContent = SYSTEM === "mac" ? {mac_label} : {linux_label};
}}

// The language: the viewer's choice (EN | KR, kept in this browser), else ?lang=ko or en in the address, else the
// browser's languages (Korean first: Korean). The page is written in English; KO has the Korean of each data-i18n key.
(() => {{
  const KO = {ko_json};
  const ATTRS = ["alt", "aria-label", "title", "content"];
  const texts = [...document.querySelectorAll("[data-i18n]")].map(e => [e, e.dataset.i18n, e.innerHTML]);
  const attrs = ATTRS.flatMap(a => [...document.querySelectorAll(`[data-i18n-${{a}}]`)]
    .map(e => [e, a, e.getAttribute(`data-i18n-${{a}}`), e.getAttribute(a)]));
  const set = lang => {{
    const ko = lang === "ko";
    document.documentElement.lang = lang;
    for (const [e, k, en] of texts) e.innerHTML = ko && k in KO ? KO[k] : en;
    for (const [e, a, k, en] of attrs) e.setAttribute(a, ko && k in KO ? KO[k] : en);
    document.querySelectorAll(".langs button").forEach(b => b.setAttribute("aria-pressed", b.dataset.lang === lang));
  }};
  let lang = null;
  try {{ lang = localStorage.getItem("lang"); }} catch (e) {{}}
  const asked = new URLSearchParams(location.search).get("lang");
  if (asked === "ko" || asked === "en") lang = asked;
  if (lang !== "ko" && lang !== "en")
    lang = (navigator.languages || [navigator.language]).find(l => /^(ko|en)(-|$)/i.test(l || ""))?.slice(0, 2).toLowerCase() || "en";
  set(lang);
  document.querySelectorAll(".langs button").forEach(b => b.addEventListener("click", () => {{
    set(b.dataset.lang);
    try {{ localStorage.setItem("lang", b.dataset.lang); }} catch (e) {{}}
  }}));
}})();

// The download button: the newest release's file for the viewer's system (the Windows zip, the macOS disk image or the
// Linux AppImage), its version and date (YYYY-MM-DD, UTC), from GitHub's API. Without it (offline, rate
// limit), the button opens the newest release's page.
fetch("https://api.github.com/repos/stardraft-editor/stardraft/releases/latest")
  .then(r => r.ok ? r.json() : Promise.reject(r.status))
  .then(rel => {{
    const ends = {{win: "win64.zip", mac: ".dmg", linux: ".appimage"}}[SYSTEM];
    const file = (rel.assets || []).find(a => a.name.toLowerCase().endsWith(ends));
    if (file) document.getElementById("download").href = file.browser_download_url;
    document.getElementById("version").textContent =
      [rel.tag_name, (rel.published_at || "").slice(0, 10)].filter(Boolean).join(" · ");
  }})
  .catch(() => {{}});

// The screenshots carousel: the arrows (and the arrow keys) scroll the slides, from the last to the first again.
// It plays by itself until the viewer uses it (an arrow, a key, a swipe or a scroll): a faint ring around the next
// arrow fills up, and when it closes the next slide shows. The ring stops while the mouse is over the carousel. With
// reduced motion, the slides change at once instead of sliding.
(() => {{
  const slides = document.getElementById("slides"), n = slides.children.length;
  const still = matchMedia("(prefers-reduced-motion: reduce)").matches;
  const at = () => Math.round(slides.scrollLeft / slides.clientWidth);
  const go = i => slides.scrollTo({{ left: ((i + n) % n) * slides.clientWidth, behavior: still ? "instant" : "smooth" }});
  const ring = document.querySelector(".carousel .ring");
  let playing = true;
  const run = () => {{
    ring.classList.remove("run");
    void ring.getBoundingClientRect();  // starts the animation again
    if (playing) ring.classList.add("run");
  }};
  ring.addEventListener("animationend", () => {{
    if (!playing) return;
    go(at() + 1);
    run();
  }});
  const stop = () => {{ playing = false; ring.classList.remove("run"); }};
  run();
  document.querySelectorAll(".carousel .controls .arrow").forEach(a => a.addEventListener("click", () => {{
    stop();
    go(at() + +a.dataset.step);
  }}));
  slides.addEventListener("keydown", e => {{
    if (e.key === "ArrowLeft" || e.key === "ArrowRight") stop(), e.preventDefault(), go(at() + (e.key === "ArrowLeft" ? -1 : 1));
  }});
  for (const ev of ["pointerdown", "wheel", "touchstart"]) slides.addEventListener(ev, stop, {{ passive: true }});

  // A click on a screenshot opens the large view; its arrows and keys go through the same slides. Esc, the close
  // button, a click beside the picture or on it closes it, at the slide it showed last.
  const box = document.getElementById("lightbox"), img = document.getElementById("lb-img");
  const cap = document.getElementById("lb-cap");
  let cur = 0;
  const show = i => {{
    cur = (i + n) % n;
    const s = slides.children[cur], pic = s.querySelector("img");
    img.src = pic.src, img.alt = pic.alt, cap.innerHTML = s.querySelector("figcaption").innerHTML;
  }};
  [...slides.children].forEach((s, i) => s.querySelector("img").addEventListener("click", () => {{
    stop();
    show(i);
    box.showModal();
    box.focus();
  }}));
  box.querySelectorAll(".arrow").forEach(a => a.addEventListener("click", () => show(cur + +a.dataset.step)));
  box.querySelector(".close").addEventListener("click", () => box.close());
  box.addEventListener("click", e => {{ if (e.target === box || e.target === img) box.close(); }});
  box.addEventListener("keydown", e => {{
    if (e.key === "ArrowLeft" || e.key === "ArrowRight") e.preventDefault(), show(cur + (e.key === "ArrowLeft" ? -1 : 1));
  }});
  box.addEventListener("close", () => slides.scrollTo({{ left: cur * slides.clientWidth, behavior: "instant" }}));
}})();
</script>
</body>
</html>
"""

# The privacy page (privacy.html). The facts come from the program: apps/editor/feedback.inc,
# crash.inc, update.inc and src/euddraft.cpp. When the program changes what it sends or keeps, change this too, and the
# date. English only.
PRIVACY_DATE = "2026-10-14"
PRIVACY = f"""
<h1>Privacy</h1>
<p class="date">Last updated {PRIVACY_DATE}</p>

<p class="short">StarDraft 2 has no accounts, no ads, no analytics and no tracking. It sends something to the developers
only when you choose to: feedback that you write, and crash reports that you allow. Both are posted without your name
as <strong>public</strong> issues on <a href="{REPO}/issues">GitHub</a>.</p>

<h2>Feedback</h2>
<p>You can send feedback from the program (Help &gt; Report feedback, the feedback button, or right-click &gt; Report
feedback). Nothing is sent until you press Send. It is sent without your name, email or
account. It contains:</p>
<ul>
  <li>the text you write</li>
  <li>what you gave feedback on (for example a list item or window title, which can be a name from your map)</li>
  <li>the workspace, the StarDraft 2 version and the Windows version</li>
</ul>
<p>It becomes a public issue on GitHub that anyone can read, so do not write sensitive or private information in it.
Until it is sent, it is kept in <code>%LOCALAPPDATA%\\StarDraft\\feedback</code>, which also keeps a list of the
feedback you sent.</p>

<h2>Crash reports</h2>
<p>When StarDraft 2 crashes, it writes a crash report on your computer, in
<code>%LOCALAPPDATA%\\StarDraft\\crashes</code>. It sends a report only if you allow it: at the next start it asks
(Send, Always send, Do not send). You can change this at any time in File &gt; Options &gt; Crash reports (Ask, Send, Do not
send). The default is Ask.</p>
<p>A report that is sent has no name or account, and contains:</p>
<ul>
  <li>the StarDraft 2 version, the Windows version and the name of the video card</li>
  <li>where it crashed (the error and the program functions it was in)</li>
  <li>the last 60 lines of the program's log</li>
</ul>
<p>It does not contain your maps. The log lines can contain file paths (which can include your Windows user name) and
names from your map, such as location or unit names. The report becomes a public issue on GitHub. The crash folder
also has a memory dump (<code>crash.dmp</code>) for debugging; StarDraft 2 does not send it.</p>

<h2>Updates and euddraft</h2>
<p>When "Look for updates on start" is on (File &gt; Options; it is on by default), StarDraft 2 asks GitHub for the newest release at each start. You
can also check from Help &gt; Check for updates. An update is downloaded from GitHub only when you choose Install. The
first time you build a project, StarDraft 2 downloads <a href="{EUDDRAFT}">euddraft</a> from GitHub. None of these
send your maps or anything you wrote.</p>

<h2>What GitHub sees</h2>
<p>Feedback, crash reports, update checks and downloads go to GitHub, which sees your IP address, like any website you
visit. GitHub's handling of it is in the
<a href="https://docs.github.com/en/site-policy/privacy-policies/github-general-privacy-statement">GitHub Privacy
Statement</a>.</p>

<h2>On your computer</h2>
<p>StarDraft 2 keeps its settings, recent maps and projects in the Windows registry
(<code>HKEY_CURRENT_USER\\Software\\StarDraft</code>) and its files in <code>%LOCALAPPDATA%\\StarDraft</code>. They stay
on your computer. You can delete them.</p>

<h2>This website</h2>
<p>This website sets no cookies of its own and has no analytics. It is hosted on GitHub Pages and uses Google Fonts, a YouTube
video (youtube-nocookie.com, loaded when you scroll to it) and GitHub's API for the newest release; these services see your
IP address. Your language choice on the main page (EN | KR) is kept in your browser.</p>

<h2>Removing a report, and questions</h2>
<p>If you sent something that you want removed, or have a question about privacy, write on
<a href="{DISCORD}">Discord</a> or open an <a href="{REPO}/issues">issue on GitHub</a>, with the link to the issue, and
we will remove it.</p>

<h2>Changes</h2>
<p>When StarDraft 2 changes what it sends, this page changes with it, with a new date.</p>
"""

PRIVACY_TEMPLATE = """<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Privacy · StarDraft 2</title>
<meta name="description" content="What StarDraft 2 sends, when, and where: feedback you write and crash reports you allow.">
<meta name="color-scheme" content="dark">
<link rel="icon" type="image/png" sizes="32x32" href="assets/app-32.png">
<link rel="preconnect" href="https://fonts.googleapis.com">
<link rel="preconnect" href="https://fonts.gstatic.com" crossorigin>
<link rel="stylesheet" href="https://fonts.googleapis.com/css2?family=Chakra+Petch:wght@500;600&family=IBM+Plex+Mono:wght@400;500&family=IBM+Plex+Sans:wght@400;500;600&display=swap">
<style>
:root {{
  --bg: #0c0e11; --line: #252a31; --text: #e9e5dc; --muted: #8e939b; --accent: #5ce096;
  --display: "Chakra Petch", "Noto Sans KR", system-ui, sans-serif;
  --sans: "IBM Plex Sans", "Noto Sans KR", system-ui, sans-serif;
  --mono: "IBM Plex Mono", ui-monospace, Consolas, monospace;
}}
* {{ box-sizing: border-box; }}
body {{ margin: 0; background: var(--bg); color: var(--text); font: 16px/1.7 var(--sans);
       -webkit-font-smoothing: antialiased; }}
.wrap {{ max-width: 760px; margin: 0 auto; padding: 0 16px; }}
@media (min-width: 700px) {{ .wrap {{ padding: 0 32px; }} }}
a {{ color: inherit; text-decoration: underline; text-underline-offset: 2px; }}
a:hover {{ color: var(--accent); }}
nav {{ display: flex; justify-content: space-between; align-items: center; padding: 24px 0;
      font: 0.75rem var(--mono); color: var(--muted); }}
nav .home {{ display: flex; align-items: center; gap: 10px; font: 600 1rem var(--display); color: var(--text);
            text-decoration: none; }}
nav .home img {{ width: 24px; height: 24px; }}
main {{ padding: 32px 0 64px; border-top: 1px solid var(--line); }}
h1, h2 {{ font-family: var(--display); font-weight: 600; letter-spacing: 0.01em; }}
h1 {{ font-size: 2.2rem; margin: 0; }}
h2 {{ font-size: 1.2rem; margin: 40px 0 8px; }}
.date {{ margin: 4px 0 32px; font: 0.8rem var(--mono); color: var(--muted); }}
.short {{ font-size: 1.1rem; padding: 16px 20px; border-left: 2px solid var(--accent); background: #13161a; }}
p, li {{ color: #cfcbc2; }}
ul {{ padding-left: 1.2em; }}
code {{ font: 0.85em var(--mono); color: var(--text); word-break: break-all; }}
footer {{ padding: 24px 0 56px; border-top: 1px solid var(--line); font: 0.8rem var(--mono); color: var(--muted); }}
</style>
</head>
<body>
<div class="wrap">
  <nav>
    <a class="home" href="./"><img src="assets/app-256.png" alt="">StarDraft 2</a>
  </nav>
  <main>
    <article>{body}</article>
  </main>
  <footer><p>StarDraft 2 is not associated with Blizzard Entertainment. It needs an installation of StarCraft to work.</p><a href="./">stardraft.app</a> <a href="help/">Help</a></footer>
</div>
</body>
</html>
"""


def build_privacy():
    return new_tab(PRIVACY_TEMPLATE.format(body=PRIVACY))



def main():
    ap = argparse.ArgumentParser(description="Builds the website (index.html, privacy.html, assets/) in a folder.")
    ap.add_argument("--out", required=True, help="the output folder (made when it is not there)")
    ap.add_argument("--roadmap", default=str(ROADMAP), help="ROADMAP.md (default: docs/project/ROADMAP.md here)")
    args = ap.parse_args()
    items, intros = parse(pathlib.Path(args.roadmap).read_text(encoding="utf-8"))
    missing = [i["id"] for i in items if i["id"] not in KO_ROADMAP]
    if missing:  # in Korean, these show in English until KO_ROADMAP has them
        print("No Korean text for " + ", ".join(missing) + " (KO_ROADMAP in website/build.py)", file=sys.stderr)
    out = pathlib.Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    for name, text in {"index.html": build(items, intros), "privacy.html": build_privacy()}.items():
        (out / name).write_text(text, encoding="utf-8", newline="\n")
    for d in sorted(ROOT.iterdir()):  # assets/ and any other folder (not the Python cache or the help sources)
        if d.is_dir() and d.name not in ("__pycache__", "help"):  # (help/: tools/help_build.py --site <dir>/help)
            shutil.copytree(d, out / d.name, dirs_exist_ok=True)


if __name__ == "__main__":
    main()
