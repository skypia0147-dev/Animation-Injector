# Animation Injector XML 작성 안내

[English](XML_GUIDE_EN.md)

동작 모드는 Animation Injector Editor로 만드는 것을 권합니다. 이 문서는 XML을 직접 쓰고 싶은 분을 위한 길잡이입니다. 자주 쓰는 것만 다룹니다. 여기 없는 기능은 에디터로 만든 뒤 **XML 미리보기(Ctrl+`)** 로 어떻게 쓰이는지 보면 됩니다. 직접 쓴 XML도 에디터에서 열면 카드가 자동으로 배치되므로, 언제든 에디터로 옮겨 갈 수 있습니다.

이 문서의 예시는 모두 Animation Injector가 그대로 읽는 파일입니다.

## 파일 위치

| 무엇 | 어디에 |
|---|---|
| XML | `Data\SKSE\Plugins\AnimationInjector\<모드 이름>\<아무 이름>.xml` |
| HKX | `Data\meshes\actors\character\` 아래. `clip`에는 이 폴더 기준 경로를 씁니다 |
| 운반 래그돌 값 | XML 옆 `Ragdoll\<들기 동작 id>.xml` ([운반 래그돌](#운반-래그돌)) |

- XML은 모드 이름 폴더 바로 안에 둡니다(더 아래 폴더는 읽지 않음).
- HKX 경로의 파일·폴더 이름에는 영문·숫자·일반 기호만 씁니다.
- XML이나 HKX를 바꾼 뒤에는 게임을 완전히 다시 시작해야 반영됩니다.
- 파일 하나에 오류가 하나라도 있으면 그 파일 전체가 무시됩니다. 게임에 넣기 전에 [검사](#검사하기)하세요.

## 가장 작은 파일

G 키(패드 RB)를 누르면 구르기 HKX를 재생합니다.

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="MyMod">
  <Start key="G" gamepad="RB" cooldown="0.5" to="Roll"/>
  <Action id="Roll" clip="Animations\MyMod\Roll.hkx">
    <Exit blend="0.2"/>
  </Action>
</AnimationSet>
```

- `<?xml … ?>`: XML 표준 선언(이 파일은 UTF-8로 저장된 XML이라는 표시). 빼도 되지만, 쓴다면 파일 맨 첫 줄에 두고 UTF-8로 저장합니다.
- `<AnimationSet>`: 파일의 맨 바깥. `version="6"`은 그대로 쓰고, `id`는 모드마다 다른 이름(영문·숫자·`_`)으로 정합니다.
- `<Start>`: 동작을 시작하는 방법. `to`가 재생할 동작입니다. `cooldown`(초)이 지나기 전에는 다시 시작하지 않습니다.
- `<Action>`: HKX 하나를 재생하는 동작. `id`는 파일 안에서 겹치지 않게 정합니다. 다른 모드에 같은 `id`가 있어도 서로 섞이지 않습니다.
- `<Exit>`: 끝날 때 원래 동작으로 돌아가는 블렌드 시간(초).

## 동작 이어 하기

무기를 뽑은 상태에서 G를 누르면 베기 1을 하고, 그 도중에 G를 다시 누르면 베기 2로 이어집니다.

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="MyMod">
  <Start key="G" gamepad="RB" cooldown="0.3" to="Slash1">
    <Check kind="actorStatus" option="weaponDrawn"/>
  </Start>
  <Action id="Slash1" clip="Animations\MyMod\Slash1.hkx" enter="0.1">
    <IFrame from="0.1" until="0.4"/>
    <HyperArmor until="0.6"/>
    <Cost stamina="20"/>
    <Transition to="Slash2" key="G" gamepad="RB" from="0.45" until="end-0.1"/>
    <MoveCancel at="0.8" blend="0.25"/>
    <Exit blend="0.2"/>
  </Action>
  <Action id="Slash2" clip="Animations\MyMod\Slash2.hkx">
    <MoveCancel at="event:MyMod_Recovery" blend="0.2"/>
    <Exit at="end-0.1" blend="0.2"/>
  </Action>
</AnimationSet>
```

| 요소 | 뜻 |
|---|---|
| `<Transition to key from until>` | `from`~`until` 사이에 키를 누르면 `to` 동작으로 넘어갑니다. 키 대신 `event="이름"`도 됩니다. 키 전환은 `press="tap\|double\|hold"`로 누르는 방식을 가를 수 있습니다(아래 「누름 종류」, 1.0.8 이상) |
| `<Transition to on="end" blend>` | 이 동작이 끝나는 순간(종료 지점) 끝내는 대신 `to`로 넘어갑니다. 동작마다 하나, 키·`from`·`until` 없음. 시각으로 끝나는 동작에서만(`<Exit at="event:…">`과 함께 쓸 수 없음) |
| `<Transition to on="release" from until>` | 차지 종료: 구간 안에서 키가 떼져 있으면 넘어갑니다. "뗀 순간"이 아니라 상태라 구간 전에 뗐으면 구간이 열리는 순간 넘어갑니다. 키는 `key`·`gamepad`·`control`로 정하고, 쓰지 않으면 이 동작을 시작한 키(시작 키나 키 전환의 키, 끝나면·키를 떼면으로 이어지는 동안 유지). NPC는 반복 동작의 `maxHold`에서만 뗀 것으로 봅니다 |
| `<Transition to on="move" from until buffer>` | 이동 전환: **차지 중**(이 동작을 시작한 키를 누르고 있는 동안)에 이동키를 누르면 넘어갑니다. 차지 키를 떼면 이동키는 아무것도 하지 않고 선입력도 버립니다(그때는 `on="release"`). 닷지처럼 키를 짧게 누르는 동작은 이동키+닷지 키를 쓰는 키 전환(`<Transition condition="방향 카드" key=…>`)으로 잇습니다. 키 전환과 같아서 구간 안에서 누르면 바로, 구간이 열리기 전에 누른 것도 선입력으로 받아 열리는 순간 넘어갑니다(`buffer="false"`면 선입력 없음). 구간이 열릴 때 이동키를 누르고 있는 것도 선입력으로 칩니다 — 누르고 있는 동안 한 번씩 이어 재생되고, 떼면 재생 중인 동작은 끝까지 재생하고 끝납니다. 조건 카드는 누르고 있는 방향(이미 뗐으면 누른 방향)으로 고릅니다(이동 방향 조건과 같은 판정, TDM 반영). 키·이벤트 없음, 플레이어만. 같은 동작으로 가면 그 동작을 처음부터 다시 재생하고, 반복 동작이 같은 동작을 고르면 끊지 않고 이어 재생합니다(차지는 그대로 유지). 방향별 대시를 조건 카드(`movementDirection`)로 고르는 데 씁니다 |
| `<Transition to on="npc" from until>` | NPC가 스스로 고르는 전환(1.1.0). 구간이 열릴 때마다 한 번, 전투 중인 NPC가 전투 대상을 상대(partner)로 두고 조건을 봅니다. 맞으면 넘어갑니다. 같이 열리는 `on="npc"` 전환이 여럿이면 파일 순서대로 보고 처음 맞는 것으로 갑니다. 플레이어는 쓰지 않습니다. 키·이벤트·`buffer` 없음, 전신 동작만 ([NPC의 공격 연계](#npc의-공격-연계)) |
| `<Transition … from="…" bufferFrom="초">` | 구간이 열리기 전에 누른 키·받은 이벤트(선입력)를 클립의 이 시각(초)부터만 받습니다(1.1.0). 그 전에 온 것은 버립니다. 예: 약공격 창에서 길게 누르면 엔진이 0.25초 뒤 파워 이벤트를 보내는데, 다음 타의 파워 전환에 `bufferFrom="0.35"`를 쓰면 그 이벤트는 버려지고 그 뒤에 누른 파워 키는 파워 창이 열릴 때 나갑니다. 선입력을 받는(`buffer`가 false가 아닌) 구간이 `from`으로 나중에 열리는 키·이벤트·이동 전환에만 씁니다 |
| `<Transition … cooldown="초">` | 이 액터가 이 전환을 탄 뒤 그 시간(게임 초, 0~600) 동안 다시 타지 않습니다(1.1.0). 어떤 전환에도 씁니다(끝내기 전환 제외) |
| `<Transition end="true" …>` | 끝내기 전환(1.0.8 이상): 다른 동작으로 가지 않고 이 동작을 바로 끝냅니다(`<Exit blend>`로 빠져나옴). 조건은 다른 전환과 같습니다: 키(`key`·`gamepad`·`control`·`input`, `press`), `event`, `on="release"`, `on="move"`, 구간(`from`·`until`·`buffer`). `to`·조건 카드·`blend`·`partnerTo`·`on="end"`는 쓰지 않습니다. 일반 동작만. 예: 이벤트로 시작한 반복 동작을 종료 이벤트로 끝내기 `<Action id="Loop" clip="…" loop="true" maxHold="600"><Transition end="true" event="StopLoop"/></Action>` |
| `<MoveCancel at blend>` | `at` 이후 이동 키를 누르면 동작을 끊고 걷기·달리기로 돌아갑니다. 전투 중인 NPC는 `at`부터 AI에게 이동을 돌려주고, AI가 움직이거나 공격하려 하면 끊습니다(가만히 있으면 끝까지 재생) |
| `<IFrame from until>` | 그 사이 무적 |
| `<HyperArmor from until>` | 그 사이 경직 저항 |
| `<TimeScale factor from until ease>` | 그 사이 세상 전체의 시간 배율(플레이어가 재생할 때만). `factor` 0.05~5(0.5면 절반 속도), `ease`는 배율까지·구간 끝에서 원래 속도까지 바뀌는 데 걸리는 실제 초(0~2, 쓰지 않으면 한 번에). 동작이 중간에 끊겨도 원래 속도로 돌아옵니다 |
| `<Rotate from until>` | 그 사이 방향을 돌릴 수 있음. True Directional Movement는 동작 중 이동 입력을 받지 않으므로, 그 사이 이동 키를 누르고 있으면 런타임이 TDM 설정대로 돌립니다(바닐라 스타일: 카메라 정면, 방향성: 카메라 기준 누른 키 방향) |
| `<Cost stamina magicka health measure at>` | 자원 소모: 스태미나·매지카·체력(체력은 마지막 1은 남김). `measure="percent"`면 각 최대치의 %(0~100), 쓰지 않으면 수치 그대로 |
| `<Exit at blend>` | 언제 끝내고 몇 초 동안 섞을지. `at`을 쓰지 않으면 클립 끝 `blend`초 전에 섞기 시작해 클립 끝에서 다 넘어갑니다(앞 클립이 끝까지 움직이며 다음 동작과 섞임, 1.2.0). `on="end"` 전환이 있으면 그 전환의 블렌드(없으면 도착 동작의 `enter`)만큼 전입니다. `blend`를 쓰지 않았으면(그래프 기본 효과) 클립 끝 0.05초 전입니다. `at`을 쓰면 그 시각에 섞기 시작하고, 클립이 먼저 끝나면 남은 시간은 클립의 마지막 자세에서 섞입니다 |

`<Action>`의 속성: `enter`(들어갈 때 블렌드 초), `attack="attackStart"`(공격 데이터: 종족의 그 이름의 공격 데이터를 동작 동안 캐릭터의 공격 데이터로 둡니다. 엔진은 피해 배율·경직·파워어택 여부를, Precision은 충돌 범위를 여기서 읽습니다. 아래 「공격 동작과 파워어택」), `air="both"`(땅·공중 모두) / `"only"`(공중에서만, 쓰지 않으면 땅에서만), `view="first"`·`"both"`(1인칭 동작, 1인칭 HKX는 `_1stPerson` 아래 같은 경로), `otherView="switch"`(시점 전환, 1.0.8 이상: 3인칭 동작을 1인칭에서, 1인칭 동작을 3인칭에서 시작하면 동작의 인칭으로 카메라를 바꿔 재생하고 끝나면 원래 인칭으로 돌아옵니다. 쓰지 않으면 다른 인칭에서는 시작하지 않습니다. `view="both"`와 1인칭 페어에는 쓸 수 없습니다. 1.0.7까지의 `firstPerson`은 읽지 않습니다), `loop="true" maxHold="3"`(반복 재생: 클립을 끝없이 이어 재생하고, `maxHold`초(기본 3)가 지나면 키를 뗀 것으로 봅니다(차지를 시작한 키를 아직 누르고 있으면 그 키를 누른 순간부터 세어, 방향별 반복 동작을 오가도 시계는 하나). 키를 떼면 전환이 없으면 그때 끝냅니다. 일반 동작만, `<Exit at>`·끝나면 전환은 쓸 수 없습니다. 무적·회전 같은 기능 시각은 동작 시작부터 세고 `end-…`를 쓸 수 없습니다. 전환의 감지 구간(`from`·`until`)은 **바퀴마다** 다시 열리고 닫히며 `until="end"`·`end-…`는 그 바퀴의 끝입니다. HKX 주석 이벤트는 바퀴마다 다시 옵니다), `optional="true"`(선택 클립, 1.1.0: 무브셋에 따라 있을 수도 없을 수도 있는 클립. 이 HKX가 기본 경로(낱개 파일·BSA)에도, OAR·DAR 폴더 어디에도 같은 이름으로 없으면 런타임이 이 동작을 만들지 않고 애니메이션 이름도 등록하지 않으며, 이 동작으로 가는 조건 행은 거짓으로 보고 다음 행으로, 끝나면 전환(`on="end"`)은 없는 것으로 보고 원래대로 끝냅니다. 캐릭터의 일반 전신 동작만(`<Pair>`·`body`·크리처 `rig` 불가). 예: MCO의 차지·전환 클립. 어디 한 곳에라도 있으면 만들어지고, OAR이 그 액터에게 줄 파일이 없으면(그 클립이 없는 무기의 무브셋) 클립이 켜지는 순간 바로 끝납니다: 반복 동작은 키를 뗀 것으로, 끝나면 전환이 있으면 그리로, 없으면 빠져나옵니다), `speed="weaponSpeedMult"`(재생 빠르기, 1.1.7: 클립을 그 그래프 float 변수의 값으로 재생합니다. 재생 중에 바뀐 값도 따라갑니다. 바닐라 공격처럼 무기 속도·특전·주문을 따르려면 `weaponSpeedMult`. 그래프에 없는 변수는 런타임이 넣습니다(처음 값 `speedStart`, 없으면 1). 동작 안의 모든 시각(기능 구간·전환 구간·`<Do at>`)은 클립 시간으로 셉니다. 빠르기가 0.5이면 `from="1"`은 실제 2초 뒤입니다. 캐릭터의 일반 전신 동작만(`<Pair>`·`body`·크리처 `rig` 불가)), `speedStart="1"`(`speed`와 함께: 동작을 시작할 때마다 그 변수를 이 값으로 둡니다. 클립의 HKX 주석이 값을 바꾸면(`PIE.@SGVF|MCO_AttackSpeed|1.2`) 그 값을 따릅니다. 예: MCO ADXP처럼 `speed="MCO_AttackSpeed" speedStart="1"`), `aimPitch="30"`(상하 조준, 1.2.0: 재생하는 동안 플레이어가 위를 보면 상체를 젖히고 아래를 보면 숙여, 공격이 보는 높이에 닿습니다. 보는 각도만큼 이 값(도, 1~60)까지 기울이고 다리와 이동은 클립 그대로입니다. 락온 중에는 대상 높이를 따라갑니다. 3인칭의 플레이어에만 적용되고 NPC는 클립 자세 그대로입니다. `AnimationInjector.ini`의 `[Input] bAimPitch = false`로 모든 동작에서 끕니다. 캐릭터의 일반 전신 동작만(`<Pair>`·`body`·크리처 `rig`·`view="first"` 불가)), `guard="true"`(막기 피격 동작, 1.2.4: 막고 있던 중에 시작되면 재생하는 동안 방어가 이어지고, 끝나면 그대로 막기로 돌아갑니다. 막기를 그만두거나(플레이어는 키를 뗌, NPC는 스스로 내림) 경직·회피·점프·래그돌·다른 동작이 끼어들면 그 순간 풀리고, 이 동작 안에서는 다시 켜지지 않습니다. 이어지는 막기 피격에도 `guard="true"`가 있으면 그 동작이 이어받습니다. 막고 있지 않을 때 시작된 동작에는 아무 일도 하지 않습니다. 캐릭터의 일반 전신 동작만(`<Pair>`·`body`·크리처 `rig` 불가)).

**바닐라 클립**(1.1.7): `clip`이 캐릭터의 그래프가 이미 재생하는 바닐라 HKX 경로이면(예: `Animations\1HM_AttackPowerBwd.hkx`·`Animations\1HM_RecoilLeft.hkx`) 이 동작은 그 바닐라 클립처럼 재생됩니다. 바닐라 HKX에는 주석이 없고 이벤트(`HitFrame`·`weaponSwing`·발소리 등)는 비헤이비어의 클립에, 이동은 animdata에 있으므로 런타임이 그 둘을 이 동작의 클립에 붙입니다. 따로 쓸 것은 없습니다. 같은 파일을 쓰는 바닐라 클립이 여럿이면 처음 찾은 것을 따르고, 1인칭은 이벤트만 붙습니다.

**이어 하기와 주석**(1.1.7): 한 동작에서 다른 동작으로 이어지는 블렌드 동안 섞여 나가는 앞 클립의 HKX 주석은 새 동작에 들어가지 않습니다(앞 클립의 다음 타 창 주석이 새 동작에서 다시 열리지 않음). 같은 동작으로 다시 들어가는 전환은 예전처럼 둘 다 받습니다.

**차지 예시**: `<Start control="rightAttack" press="hold" to="ChargeStart"/>` → ChargeStart의 `<Transition to="ChargeLoop" on="end"/>`와 `<Transition condition="ChargeLevel" on="release" from="0.2"/>` → `<Action id="ChargeLoop" loop="true" maxHold="3">`의 `<Transition condition="ChargeLevel" on="release"/>` → 조건 카드 ChargeLevel에서 `<Check kind="heldTime" compare="ge" value="1.5"/>`로 강·약 발동.

**닷지와 경직으로 끊기기** (1.1.9):

- 전신 동작은 모두 다른 모드의 닷지로 끊깁니다. 동작 중 언제든 닷지가 들어오면 0.1초 안에 동작이 끝나고 닷지가 나갑니다. 선언할 것은 없고, 닷지 모드가 그래프(1hm_behavior)에 넣은 신호를 로드할 때 찾습니다(로그 `[ActionYield]`). 동작에 그 신호의 `<Transition event="…">`가 있으면 그 전환이 먼저입니다.
- 전신 동작은 모두 경직으로 끊깁니다. 경직을 막으려면 `<HyperArmor>`(경직 저항)나 `<IFrame>`(무적)을 씁니다. 둘 다 닷지는 막지 않습니다.
- `<Pair>`는 끊기지 않습니다(엔진이 잡고 있음).
- 경직을 재생하는 동작에는 `signal="Staggered"`를 답니다. 바닐라 경직처럼 닷지로 빠져나올 수 없고, 조건 `actorStatus="staggered"`가 참이 되어 다른 세트의 공격이 그 중에 시작하지 않게 할 수 있습니다. 그 동작이 끝나면 엔진의 경직 표시도 함께 꺼집니다(1.2.2).
- 1인칭에서 재생 중인 동작은 닷지로 끊기지 않습니다(닷지 모드의 신호가 3인칭 그래프에 있음). 경직으로는 끊깁니다.
- `AnimationInjector.ini`의 `[Input] bBlockCancel = true`(기본 꺼짐)이면 플레이어의 막기도 공격(`attack=` 동작과 공격 사이를 잇는 동작)을 언제든 끊고 바로 막습니다. 공격 키를 누르고 0.2초 안에 누른 막기는 끊지 않으며, 다시 눌러야 합니다. 활·석궁, NPC, 공격이 아닌 동작은 해당하지 않습니다.

**공격 동작과 파워어택** (1.0.9에서 실측):

- 파워어택 동작은 `attack`에 파워어택 데이터를 씁니다: `attackPowerStartInPlace`(제자리), `attackPowerStartForward`, `attackPowerStartBackward`, `attackPowerStartLeft`, `attackPowerStartRight`, `attackPowerStartSprint`(질주) 등. 그러면 바닐라 파워어택과 같이 피해가 종족 데이터의 배율(기본 2배)이 되고, 타격이 파워어택으로 처리됩니다(`IsPowerAttacking`).
- 스태미나는 엔진이 깎습니다: 타격 순간(HKX의 `HitFrame` 주석)마다 바닐라 파워어택과 같은 양이 빠집니다. `HitFrame`이 둘인 다단 파워어택은 두 번 빠집니다(바닐라 비헤이비어로 재생해도 같습니다). 그래서 **파워어택 동작에는 `<Cost>`(또는 `cost` 기능)로 스태미나를 쓰지 않습니다.** 쓰면 둘 다 빠집니다. 약공격 데이터(`attackStart`)는 엔진이 스태미나를 깎지 않으므로, 약공격에 비용을 두려면 `<Cost>`를 씁니다.
- 런타임은 바닐라처럼 스태미나가 없을 때 파워어택을 막지 않습니다. 막으려면 그리로 가는 시작·전환 안에 조건을 넣습니다: `<Transition to="Power" control="rightAttack" press="hold"><Check kind="resource" option="stamina" measure="current" compare="gt" value="0"/></Transition>`.
- 공격 키로 넘어가는 전환은 동작 중 누른 키(선입력 포함)를 게임에 넘기지 않으므로, 선입력만으로는 스태미나가 빠지지 않습니다. 동작이 실제로 시작되어 타격 순간에 빠집니다.
- 파워어택 특전은 공격 데이터의 종류를 봅니다. 예: Savage Strike(한손)·Devastating Blow(양손)는 제자리 파워어택(`attackPowerStartInPlace`)에만, Critical Charge는 질주 파워어택(`attackPowerStartSprint`)에만 붙습니다. 바닐라와 같은 특전을 받으려면 그 공격에 맞는 방향의 데이터를 고릅니다.
- 클립에는 `HitFrame` 주석이 있어야 엔진이 타격(과 파워어택 스태미나)을 처리합니다. `weaponSwing`은 휘두르는 소리 등에 쓰입니다.

**시각 쓰는 법**: `0.4`(클립 시작부터 초), `end`(클립 끝), `end-0.1`(끝 0.1초 전), `event:이름`(HKX 주석 이벤트가 오는 순간).

`<Transition>`의 `from`도 끝 기준으로 쓸 수 있습니다(1.1.8). 이때 `until`은 그보다 뒤의 끝 기준 시각이거나 생략(클립 끝)입니다. 예: MCO 차지 공격은 `<Transition to="PowerLoop1" event="MCO_ChargedAttack" from="end-0.12"/>`. 클립에 `MCO_ChargedAttack` 주석이 있는 강공격만 끝 0.12초 전에 루프로 넘어가고, 주석이 없는 강공격은 그대로 끝납니다(구간 전에 온 이벤트는 선입력으로 기억). 구간이 동작의 끝나는 시점(`<Exit>`, 기본은 `blend`만큼 클립 끝 전)보다 늦어도, 이벤트나 키가 이미 왔고 조건이 맞으면 동작은 구간까지 재생된 뒤 넘어갑니다. 도중에 조건이 틀려지면 그때 끝납니다(1.2.6).

## 조건으로 고르기

질주 키를 누르면 이동 방향에 따라 다른 회피를 합니다. 무기를 뽑았고 스태미나가 10 이상일 때만 합니다.

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="MyDodge">
  <Start control="sprint" cooldown="0.3">
    <Check kind="actorStatus" option="weaponDrawn"/>
    <Check kind="resource" option="stamina" measure="current" compare="ge" value="10"/>
    <Row to="DodgeBack"><Check kind="movementDirection" option="back"/></Row>
    <Row to="DodgeLeft"><Check kind="movementDirection" option="left"/></Row>
    <Row to="DodgeRight"><Check kind="movementDirection" option="right"/></Row>
    <False/>
  </Start>
  <Action id="DodgeBack" clip="Animations\MyDodge\Back.hkx">
    <IFrame until="0.4"/>
    <MoveCancel at="0.6" blend="0.3"/>
  </Action>
  <Action id="DodgeLeft" clip="Animations\MyDodge\Left.hkx">
    <IFrame until="0.4"/>
    <MoveCancel at="0.6" blend="0.3"/>
  </Action>
  <Action id="DodgeRight" clip="Animations\MyDodge\Right.hkx">
    <IFrame until="0.4"/>
    <MoveCancel at="0.6" blend="0.3"/>
  </Action>
</AnimationSet>
```

`<Start>` 안에 조건을 쓰는 순서:

1. 맨 위의 `<Check>`는 공통 조건입니다. 모두 맞아야 아래로 갑니다.
2. `<Row to="동작">`은 위에서부터 보고, 안의 조건이 모두 맞는 첫 행의 동작을 재생합니다. `match="any"`를 쓰면 하나만 맞아도 됩니다.
3. `<False>`는 아무것도 맞지 않을 때입니다. 비워 두면 아무것도 하지 않습니다. `<False to="동작"/>`으로 다른 동작을 재생할 수도 있습니다.
4. 행 없이 공통 조건만 쓸 때는 `<True to="동작"/>`을 씁니다.

- 조건을 뒤집으려면 `not="true"`를 붙입니다. 여럿 중 하나만 맞으면 되는 조건은 `<Or>…</Or>`로 묶습니다.
- 여러 곳에서 같은 조건을 쓰려면 루트에 `<Condition id="이름">`으로 한 번 쓰고 `condition="이름"`으로 가리킵니다.
- `<Transition>`과 QTE 결과도 같은 방법으로 조건을 쓸 수 있습니다.

자주 쓰는 조건:

| `kind` | 더 쓰는 속성 | 참일 때 |
|---|---|---|
| `actorStatus` | `option="weaponDrawn\|combat\|sneaking\|blocking\|sprinting\|swimming\|mounted\|staggered\|ragdoll\|recovering\|bleedingOut\|killmove\|paired\|attacking"`(쉼표로 여럿이면 그중 하나) | 그 상태일 때. `staggered`는 바닐라 경직과 `signal="Staggered"`를 단 동작(1.1.9). `attacking`은 공격 단계(휘두르기·활 당기기·방패 밀치기 등) 중이거나 그래프의 `IsAttacking`이 켜졌을 때(BFCO처럼 비헤이비어 모드가 재생하는 공격), 또는 어느 파일이든 공격 동작(`attack=`)·공격 사이를 잇는 동작이 재생 중일 때(1.2.0) |
| `air` | `option="any\|falling\|rising"`; `falling`·`rising`은 `compare` `value`(떨어진 거리)도 | 공중에 있을 때(아무거나 / 떨어지는 중 / 오르는 중) |
| `protection` | `option="essential\|protected"` | 필수·보호 대상일 때 |
| `female` `interior` `child` | 없음 | 그럴 때 |
| `actorType` | `option="player\|npc\|animal\|creature\|undead\|daedra\|dwarven\|dragon"` | 그 액터가 플레이어·NPC·그 종류일 때. 이벤트 시작을 플레이어만 쓰려면 공통 조건으로 `<Check kind="actorType" option="player"/>` |
| `resource` | `option="health\|stamina\|magicka"` `measure="current\|percent"` `compare` `value` | 값 비교 |
| `equippedType` | `hand="left\|right"` `type` | 그 손에 그 종류: `sword` `dagger` `axe` `mace` `greatsword` `battleaxe` `warhammer` `bow` `crossbow` `staff` `shield` `spell` `torch` `unarmed` |
| `attackState` | `state` | 공격 단계: `none` `draw` `swing` `hit` `bowDraw` `bowDrawn` `bowReleased` 등 |
| `movementDirection` | `option="forward\|back\|left\|right\|none"` | 이동 키 방향. True Directional Movement의 방향성 모드에서는 캐릭터가 입력 쪽으로 돌아 앞으로 달리므로, 이동 키를 누르고 있으면 항상 `forward`입니다(TDM이 없거나 다른 모드면 키 그대로) |
| `chance` | `value`(0~100) | 그 확률로 |
| `magicEffect` `perk` `spell` `race` `faction` `keyword` | `plugin="모드.esp"` `form="16진수 ID"` | 그것을 가졌을 때. 플러그인이 설치되지 않았거나 그 폼이 없으면 가진 것이 없으므로 거짓(1.2.1, `not="true"`면 참) |
| `keyword` `wornKeyword` `equippedKeyword` | `keyword="WeapTypeClaw"`(Editor ID) — `plugin` `form` 대신. `equippedKeyword`는 `option="left\|right\|either"` | 그 키워드를 가졌을 때(본인·착용한 장비·그 손의 장비). 이름은 대소문자를 가리지 않고, 두 플러그인이 같은 이름을 쓰면 나중에 로드된 쪽. 어떤 플러그인에도 없는 이름이면 그 키워드를 가진 것이 없으므로 거짓(1.1.0, 로그에 info 한 줄). 그래서 다른 모드의 키워드를 조건 줄 하나에 넣어도 그 모드가 없는 사용자에게는 그 줄만 맞지 않습니다 |
| `global` | `plugin` `form` `equals` | 글로벌 값이 같을 때. 그 글로벌이 없으면 거짓(1.2.1) |
| `previousAction` | `actions="A,B"`(이 파일의 동작) `within="초"` | 직전에 그 동작을 했을 때 |
| `weather` | `option="pleasant\|cloudy\|rainy\|snow"` | 그 날씨 |
| `hitReceived` | `option="normal\|power\|bash\|sneak\|blocked"` `within="초"` | 마지막으로 맞은 무기 공격이 일반(파워어택·방패 밀치기 아님)·파워어택·방패 밀치기·기습·막음일 때. 마법은 세지 않음. 막았을 때 `<Start event="blockHitStart">`에 `within="0.5"`로 씁니다 |
| `recentEvent` | `events="이벤트,이벤트"` `within="초"` | 그 애니메이션 이벤트 중 하나를 그 시간 안에 받았을 때(그래프로 보낸 이벤트와 그래프가 보낸 이벤트 모두). 질주 공격 직후의 `sprintStop`을 거르려면 `<Check kind="recentEvent" events="attackStop" within="0.5" not="true"/>` |
| `foot` | `option="left\|right"` | 마지막으로 땅에 닿은 발이 왼발·오른발일 때(이동 애니메이션의 `FootLeft`·`FootRight` 중 나중에 온 것, 속도와 상관없음). 멈출 때 발에 맞는 정지 동작: `<Start event="moveStop"><Check kind="actorType" option="player"/><Row to="StopLeft"><Check kind="foot" option="left"/></Row><False to="StopRight"/></Start>` |
| `gameHour` | `compare` `value` | 게임 시각 비교 |
| `heldTime` | `compare` `value` | 이 동작을 시작한 키를 누르고 있던 시간(초). 차지 종료 전환이 고를 때는 누른 순간부터 뗀 순간까지. 플레이어만(NPC는 판정 불가) |
| `held` | `control` | 그 게임 동작(`rightAttack` 등, 전환의 `control`과 같은 이름)에 묶인 키를 지금 누르고 있는지(1.1.8). 플레이어가 바꾼 키·게임패드를 따라감. 플레이어가 아니면 거짓. 예: MCO 차지는 공격을 아직 누르고 있을 때만 루프로 `<Row to="PowerLoop1"><Check kind="held" control="rightAttack"/></Row>`. 다른 모드가 게임에 넘기지 않은 입력(For Honor Power Attack의 우클릭 등)도 누른 것으로 봅니다(1.2.6). |
| `space` | `distance` `direction="selfForward\|selfBack\|selfLeft\|selfRight"` | 그 방향에 그만큼 빈 공간이 있을 때 |
| `distance` | `compare` `value`; `measure="reach"`(1.1.0) | 상대(partner)와의 거리. `measure="reach"`면 무기 길이를 넘어선 거리(거리 − 이 액터의 공격 거리 − 상대의 반경)라 0은 상대가 무기 끝에 닿는 거리, 0보다 작으면 이미 닿는 거리입니다. 숫자 하나로 단검과 대검에 모두 맞습니다. 상대가 있는 시작·전환에서만(페어, 전투 대상 시작, `on="npc"` 전환, 전투 시작) |
| `graphVariable` | `variable="이름"` `type="bool\|int\|float"` `compare` `value` | 그 액터의 그래프 변수 비교(1.1.0, bool은 0·1). 조건이 쓰는 변수는 런타임이 3인칭 캐릭터 그래프에 넣으므로 비헤이비어 패치가 없어도 HKX 주석(Payload Interpreter `@SGVI\|이름\|값` 등)이 값을 쓸 수 있습니다. 이미 있는 변수(그 비헤이비어 모드가 만든 것)는 그대로 씁니다. `compare="exists"`(값 없음)는 값 대신 그 변수가 그래프에 있는지 봅니다. 이 검사가 쓰는 변수는 그래프에 넣지 않으므로 비헤이비어 패치가 설치됐는지 알 수 있습니다(하위 비헤이비어의 변수도 찾습니다). 예: NBTP - MCO는 `<Check kind="graphVariable" variable="MCO_BlendLength" type="float" compare="exists" not="true"/>`로 MCO의 Nemesis 패치가 있으면 시작하지 않습니다. 같은 변수를 다른 파일이 값으로 비교하면 런타임이 넣으므로 늘 있음이 됩니다 |

`compare`는 `lt`(작다) `le`(작거나 같다) `eq`(같다) `ge`(크거나 같다) `gt`(크다) `range`(`value`~`upper` 사이)입니다.

## 이벤트로 기능 실행하기

HKX에 넣은 주석 이벤트가 오면 기능을 실행합니다. 이벤트와 기능은 `<EventRegistry>`에 한 번 등록하고, 세기 같은 값은 동작마다 `<EventValues>`에 씁니다. 클립의 정해진 시각에 실행하려면 `<Do at="초">`를 씁니다.

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="MyMod">
  <EventRegistry>
    <Event name="MyMod_Sheathe">
      <Do op="hide"/>
    </Event>
    <Event name="MyMod_Draw">
      <Do op="show"/>
    </Event>
    <Event name="MyMod_Kick">
      <Do op="strike" pick="combatTarget" reaction="stagger"/>
    </Event>
  </EventRegistry>
  <Start key="V" to="Kick"/>
  <Action id="Kick" clip="Animations\MyMod\Kick.hkx">
    <EventValues>
      <Event name="MyMod_Kick">
        <Do op="strike" ratio="1.5" strength="0.5"/>
      </Event>
    </EventValues>
    <Do at="0.35" op="shake" strength="0.4" duration="0.3"/>
    <Do at="0.35" op="sound" file="sound\fx\mymod\kick.wav"/>
    <Exit blend="0.2"/>
  </Action>
</AnimationSet>
```

기능은 이벤트를 보낸 액터(그 동작을 재생하는 액터)에게 적용됩니다.

등록의 `<Do>`에 값을 직접 써 두면, 보낸 동작이 `<EventValues>`를 주지 않을 때 그 값으로 실행합니다(1.1.0). 다른 모드의 동작이 재생하는 클립(OAR로 바꿔 넣은 클립 등)에서 오는 이벤트에 값을 주는 방법입니다. 동작이 `<EventValues>`를 주면 등록의 값은 전부 그것으로 바뀝니다. 흔들기·타격의 `duration`은 등록에 쓰지 않습니다.

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="MyMod">
  <EventRegistry>
    <Event name="MyMod_Special">
      <Do op="strike" pick="area" radius="800" angle="60" ratio="5" reaction="stagger" strength="1"/>
    </Event>
  </EventRegistry>
</AnimationSet>
```

| `op` | 하는 일 | 주요 값 |
|---|---|---|
| `hide` / `show` | 무기·방패 숨기기 / 다시 보이기 | |
| `magic` | 마법 효과: `action="cast"` 자신에게 한 번 시전, `action="add"` 붙여 두기(능력·질병이 아닌 주문은 시전), `action="remove"` 떼기(원래 가진 것도) | `action` `plugin` `form` |
| `iframeOn` / `iframeOff` | 무적 켜기 / 끄기 | |
| `armorOn` / `armorOff` | 경직 저항 켜기 / 끄기 | |
| `rotateOn` / `rotateOff` | 방향 돌리기 허용 / 끄기 | |
| `cost` | 자원 소모(체력은 마지막 1은 남김) | `stamina` `magicka` `health`; 등록의 `measure="percent"`면 최대치의 % |
| `shake` | 카메라 흔들기(플레이어) | `strength` `duration` |
| `timeOn` / `timeOff` | 시간 배율 바꾸기 / 되돌리기(플레이어). 일반 동작의 시각 기능으로는 쓰지 않고 `<TimeScale>`을 씁니다 | `factor`(0.05~5, 0.5면 절반 속도), `ease`(배율까지·되돌릴 때 걸리는 실제 초, 0~2) |
| `stopVelocity` | 미끄러지는 속도 멈추기 | |
| `strike` | 무기 피해로 때리기 | 대상 `pick="combatTarget\|partner\|crosshair\|area"`, 반응 `reaction="none\|stagger\|push"`; 값 `ratio`(무기 피해 배율) 또는 `amount`(고정 피해), `strength`(경직)·`force`(밀쳐내기) |
| `ragdoll` | 래그돌로 넘어뜨리기 | `direction="down\|up\|forward\|backward\|left\|right"`; 값 `force`(0~20) |
| `fireArrow` | 장착한 화살을 조준점으로 쏘기(플레이어) | 값 `damage`(풀차징 피해의 %) |
| `sound` | 소리 재생 | `file="sound\…\a.wav"` 또는 `plugin` `form`; 값 `volume`(0~1) |
| `globalSet` | 글로벌 값 바꾸기 | `plugin` `form` `restore="end"`(끝나면 되돌림); 값 `value` |
| `modEvent` | Papyrus에 모드 이벤트 보내기 | `name` `text`; 값 `number` |
| `animEvent` | 애니메이션 이벤트를 그 액터의 그래프가 보낸 것처럼 전달(1.1.0). 엔진이 그 이름에 하는 일이 그대로 일어납니다. 예: `AttackWinStart`/`AttackWinEnd`는 바닐라 NPC가 다음 공격을 고르는 창을 열고 닫음 ([NPC의 공격 연계](#npc의-공격-연계)) | `name` |
| `cancel` | 페어 끝내기 | |
| `gripHold` | 무기 잡기 유지: 그 순간 손의 무기 뼈(오른손 Weapon, 왼손 Shield) 값을 동작이 끝난 뒤에도 유지 ([무기 잡기 유지](#무기-잡기-유지)) | `hand="right\|left\|both"`, `view="third\|first\|both"`(기본 third) |
| `gripRelease` | 잡기 유지 풀기(바로) | `hand`, `view` |
| `attackDataOn` | 공격 데이터 바꾸기(1.1.0): 그 액터의 공격 데이터를 종족의 그 이름 공격 데이터로 둡니다. 동작의 `attack=`보다 우선합니다 ([이벤트로 공격 데이터 바꾸기](#이벤트로-공격-데이터-바꾸기)) | `name`(공격 데이터의 이벤트 이름: `attackStart`, `attackStartLeftHand`, `bashStart` …), `duration`(초, 그 시간 뒤 끝남) |
| `attackDataOff` | 바꾼 공격 데이터 끝내기: 동작의 `attack=` 값(없으면 바꾸기 전 값)으로 돌아갑니다 | |
| `graphSet` | 그래프 변수 쓰기(1.2.0): `<VariableRegistry>`에 등록한 변수를 등록한 형식(bool은 0이 아니면 참, int, float)으로 씁니다. 다음에 쓸 때까지 그래프에 남고 세이브에도 저장됩니다. OAR 조건(`CompareValues`의 그래프 변수)이 읽는 모드 자체 상태를 esp·주문 없이 둘 때 씁니다. 값은 등록의 것이며 동작의 `<EventValues>`로 바꾸지 않습니다 | `name`, `value` |

켜 두는 기능(숨기기·무적 등)은 짝 기능(`show`·`iframeOff` 등)이 오거나 이어지는 동작이 모두 끝나면 꺼집니다. 다만 등록된 이벤트로 켠 `iframeOn`·`armorOn`·`rotateOn`·`timeOn`은 짝 기능을 등록한 이벤트가 있으면 애니메이션이 끝나도 그 이벤트가 올 때까지 유지됩니다(사망·래그돌·불러오기 때는 꺼짐). 단, 켜는 이벤트를 보낸 HKX가 그보다 뒤에 끄는 이벤트도 보내면 구간처럼 동작합니다: 끄는 이벤트가 오거나 그 HKX가 끝나거나 끊기면 꺼집니다. 우리 동작이든 다른 모드·바닐라 HKX든 같습니다. 등록의 켜는 기능에 `duration`(초, 0~60)을 주면 그 시간이 지나면 꺼집니다. 그 전에 끄는 이벤트가 오면 그때 꺼지고, HKX가 끝나거나 끊겨도 남은 시간은 유지됩니다(시간 배율은 실제 초, 그 밖은 게임 시간).

이벤트로 실행하는 기능에는 `delay`(초)를 값으로 주어 늦출 수 있습니다(활 발사 제외). 페어의 `<Do at>`에는 `target="initiator\|receiver\|both\|player"`로 누구에게 적용할지 정합니다.

## 그래프 변수 등록하기 (VariableRegistry)

1.1.0. `<VariableRegistry>`에 적은 그래프 변수는 런타임이 3인칭 캐릭터 그래프에 넣습니다(플레이어와 NPC 모두). 비헤이비어 패치나 다른 변수 등록 플러그인 없이, Open Animation Replacer(OAR) 조건·HKX 주석·다른 SKSE 플러그인이 그 이름으로 읽고 씁니다.

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="MyMoveset">
  <VariableRegistry>
    <Variable name="iMyMoveset_MoveInput" type="int" source="moveInput"/>
    <Variable name="iMyMoveset_Stance" type="int"/>
  </VariableRegistry>
</AnimationSet>
```

- `name`: 영문·숫자·`_` 1~64자. 이름은 모든 모드가 함께 쓰므로 모드 이름을 앞에 붙이세요. `type`: `bool` `int` `float`. 처음 값은 0(false)입니다.
- `source`가 없으면 이름만 등록합니다. 값은 다른 곳(다른 플러그인의 `SetGraphVariableInt`, Payload Interpreter 주석 등)이 씁니다.
- `source="moveInput"`(`type="int"`)이면 런타임이 **플레이어의 이동 입력 방향**을 그 변수에 둡니다: 0 없음, 1 앞, 2 오른쪽, 3 뒤, 4 왼쪽. 키보드와 패드 왼쪽 스틱 모두 읽고, 대각선은 큰 쪽으로 봅니다. True Directional Movement가 캐릭터를 돌려도 누른 키 그대로입니다. 값이 바뀔 때만 씁니다. NPC는 입력이 없으므로 0입니다.
- `source="strafeInput"`(`type="int"`)은 같은 값이되, 이동 키가 캐릭터를 옆·뒤로 움직이는 대신 **돌리는** 동안에는 0입니다(True Directional Movement의 방향성 설정, 타깃 락이 없을 때). 무브셋의 좌·우·뒤 공격처럼 "옆으로 움직일 때만" 골라야 하는 조건에 씁니다. TDM의 글로벌(`TDM_DirectionalMovement`)을 OAR 조건으로 직접 보면 동작(콤보) 도중에는 맞지 않습니다: TDM은 동작 중 이동 입력을 받지 못해 설정과 무관하게 방향성으로 보고합니다.
- `source="foot"`(`type="int"`, 1.2.0)이면 런타임이 **마지막으로 땅에 닿은 발**을 그 변수에 둡니다: 1 왼발(`FootLeft`), 2 오른발(`FootRight`), 불러온 뒤 첫걸음 전에는 0. 플레이어와 NPC 모두, 걷기·달리기 클립의 발 이벤트로 씁니다. 멈춤 idle을 OAR에서 발에 따라 고를 때 씁니다(동작을 재생하지 않으므로 발도·납도·막기가 그대로 됩니다).
- 그래프에 이미 같은 이름의 변수가 있으면(그 비헤이비어 모드가 만든 것) 그대로 씁니다. 종류가 다르면 넣지 않고 로그에 남깁니다.
- 등록 이벤트나 클립 시각에서 값을 바꾸려면 `<Do op="graphSet" name="…" value="…"/>`를 씁니다(1.2.0). 예: `<Event name="MyMod_LoopStart"><Do op="graphSet" name="bMyMod_Loop" value="1"/></Event>`.
- 파일은 `<VariableRegistry>`만 가져도 됩니다. 한 파일에 256개까지입니다.

OAR 조건에서는 이렇게 읽습니다(앞으로 이동 키를 누른 채 하는 공격의 예):

```json
{
  "condition": "CompareValues",
  "Value A": { "graphVariable": "iMyMoveset_MoveInput", "graphVariableType": "Int" },
  "Comparison": "==",
  "Value B": { "value": 1.0 }
}
```

## HKX 주석 명령 (`AI.`)

HKX 주석에 `AI.명령|값|값`을 넣으면 등록 없이 그 시각에 기능이 실행됩니다. 값은 주석에 적은 그대로 쓰므로 다른 모드·바닐라 HKX에서도 똑같이 동작합니다. 명령 이름은 대소문자를 가리지 않고, 값은 모두 적어야 합니다. 기능은 주석을 보낸 액터에게 적용됩니다.

| 명령 | 하는 일 |
|---|---|
| `AI.IFrameOn[\|지속]` / `AI.IFrameOff` | 무적 켜기 / 끄기 |
| `AI.ArmorOn[\|지속]` / `AI.ArmorOff` | 경직 저항 켜기 / 끄기 |
| `AI.RotateOn[\|지속]` / `AI.RotateOff` | 방향 돌리기 허용 / 끄기 |
| `AI.TimeOn\|배율\|전환[\|지속]` / `AI.TimeOff` | 시간 배율(플레이어). 배율 0.05~5, 전환 0~2 실제 초 |
| `AI.Hide` / `AI.Show` | 무기 숨기기 / 보이기 |
| `AI.MagicAdd\|플러그인\|폼` · `AI.MagicRemove\|…` · `AI.MagicCast\|…` | 마법 효과 붙이기 · 떼기 · 시전 |
| `AI.Cost\|스태미나\|매지카\|체력` · `AI.CostPercent\|…` | 자원 소모(양 / 최대치의 %) |
| `AI.CamShake\|세기\|시간` | 카메라 흔들기(플레이어) |
| `AI.StopVelocity` | 미끄러지는 속도 멈추기 |
| `AI.Ragdoll\|방향\|힘` | 래그돌(방향 down·up·forward·backward·left·right, 힘 0~20) |
| `AI.FireArrow\|피해` | 화살 쏘기(풀차징 피해의 %, 플레이어) |
| `AI.Sound\|파일\|뼈\|음량` · `AI.SoundForm\|플러그인\|폼\|뼈\|음량` | 소리 재생(뼈 spine·head·rightHand·leftHand·root) |
| `AI.GlobalSet\|플러그인\|폼\|값` | 글로벌 값 바꾸기(되돌리기 없음) |
| `AI.ModEvent\|이름\|글\|숫자` | Papyrus에 모드 이벤트 보내기 |
| `AI.CancelPair` | 페어 끝내기 |
| `AI.GripHold\|손\|시점` | 무기 잡기 유지 (손 right·left·both, 시점 third·first·both) |
| `AI.GripRelease\|손\|시점` | 잡기 유지 풀기 |
| `AI.AttackDataOn\|이름` | 공격 데이터 바꾸기 (이름 뒤에 `\|초`를 붙이면 그 시간 뒤 끝남) |
| `AI.AttackDataOff` | 바꾼 공격 데이터 끝내기 |
| `AI.SheathSyncOn\|칼집 본\|달린 노드\|섞는 시간` / `AI.SheathSyncOff\|섞는 시간` | 칼집 싱크 켜기 / 끄기(1.2.4, 아래) |

**칼집 싱크**: 뽑거나 넣는 동작에서 칼과 칼집의 간격을 HKX에서 만든 그대로 보이게 합니다. 캐릭터의 체형과 스켈레톤이 달라도 칼집이 오른손 무기를 따라갑니다. 예: `AI.SheathSyncOn|WeaponBack|WeaponBackDefault|0.15` … `AI.SheathSyncOff|0.25`

- 칼집 본: `WeaponBack`(양손검·양손도끼) · `WeaponSword` · `WeaponDagger` · `WeaponAxe` · `WeaponMace`.
- 달린 노드: 사용자의 칼집이 이 노드에 달려 있을 때만 움직입니다. XPMSSE의 노드 이름에서 `MOV `를 뺀 이름입니다(`WeaponBackDefault`, `WeaponBackSWP`, `WeaponSwordDefault` 등). 다른 스타일을 고른 사용자의 칼집은 건드리지 않습니다. 비우면(`AI.SheathSyncOn|WeaponBack||0.15`) 어디에 달려 있든 움직입니다. `MOV ` 노드가 없는 스켈레톤은 `<칼집 본>Default`로 봅니다.
- 섞는 시간: 0~5초. 원래 자리와 싱크 자리 사이를 옮겨 가는 시간입니다.
- 시각은 이벤트가 아니라 클립의 시각으로 따집니다. 칼이 손에 있는 동안만 켜세요. 뽑는 동작은 시작(0초)부터 칼끝이 칼집을 벗어난 뒤까지, 넣는 동작은 시작부터 `weaponSheathe` 직전까지입니다. 끄는 주석이 없으면 클립 끝까지입니다.
- 앞뒤 동작과 섞여 손이 이 클립의 자세에서 벗어난 동안에는 따라가지 않습니다. 위치와 각도만 맞추고 크기는 바꾸지 않습니다. XML 선언은 필요 없습니다.

타격(`strike`)은 설정이 많아 명령이 없습니다. 이벤트 등록으로 씁니다. 켜는 명령의 끄기는 위의 규칙을 따르고, 끄는 명령은 언제든 보낼 수 있으므로 끄는 명령을 넣지 않으면 사망·래그돌·불러오기 전까지 켜져 있습니다. 명령과 등록 이벤트는 같은 기능으로 취급합니다(`AI.IFrameOff`는 등록 이벤트가 켠 무적도 끕니다).

## Payload Interpreter 주석 (`PIE.`)

1.1.0. MCO와 그 무브셋의 클립에는 Payload Interpreter용 주석이 들어 있습니다. Payload Interpreter가 설치돼 있지 않으면 런타임이 그중 세 가지를 직접 처리합니다. 그래서 이 세 가지만 쓰는 무브셋은 Payload Interpreter 없이 동작합니다.

| 주석 | 하는 일 |
|---|---|
| `PIE.@SGVI\|변수\|값` | 그 액터의 그래프 int 변수 쓰기 (예: `MCO_nextattack`) |
| `PIE.@SGVF\|변수\|값` | 그래프 float 변수 쓰기 (예: `MCO_AttackSpeed`) |
| `PIE.@CAMSHAKE\|세기\|초` | 카메라 흔들기 |

- Payload Interpreter가 설치돼 있으면 런타임은 `PIE` 주석에 손대지 않습니다. 명령은 한 번만 실행됩니다.
- 변수는 그래프에 있어야 써집니다. 조건(`graphVariable`)이 읽거나 `<VariableRegistry>`에 등록한 변수는 런타임이 넣어 둡니다.
- 그 밖의 Payload Interpreter 명령(`@CAST` 등)과 모드별 매크로(`PIE.$이름`)는 처리하지 않습니다. 그런 주석을 쓰는 모드는 Payload Interpreter나 그 모드의 플러그인이 필요합니다.
- 이벤트 이름 `PIE`는 런타임이 모든 그래프에 등록합니다.

## 무기 잡기 유지

무기를 역수로 고쳐 잡는 동작처럼, 동작이 끝난 뒤에도 무기를 쥔 모양을 그대로 두고 싶을 때 씁니다(1.0.9 이상). H를 누르면 역수로 고쳐 잡고 그 그립을 유지하며, J를 누르면 다시 정상으로 잡습니다.

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="MyGrip">
  <Start key="H" to="Reverse">
    <Check kind="actorStatus" option="weaponDrawn"/>
  </Start>
  <Start key="J" to="Normal">
    <Check kind="actorStatus" option="weaponDrawn"/>
  </Start>
  <Action id="Reverse" clip="Animations\MyGrip\ReverseGrip.hkx">
    <Do at="0.6" op="gripHold" hand="right"/>
    <Exit blend="0.2"/>
  </Action>
  <Action id="Normal" clip="Animations\MyGrip\NormalGrip.hkx">
    <Do at="0" op="gripRelease" hand="right"/>
    <Exit blend="0.2"/>
  </Action>
</AnimationSet>
```

- `gripHold`는 그 순간 손에 대한 무기 뼈의 위치·회전(오른손 `Weapon`, 왼손 `Shield`)을 기억하고, 그 뒤 재생되는 모든 애니메이션(공격, 부위 동작 포함)에서 그 값으로 유지합니다. 몸과 팔은 애니메이션대로 움직이고 무기를 쥔 모양만 남습니다.
- `gripRelease`는 그 프레임에 바로 풀고 애니메이션 값으로 돌아갑니다. 풀기 동작의 첫 프레임을 역수 자세로 만들면 이음매가 보이지 않습니다.
- 저절로 풀리는 때: 무기를 넣을 때, 그 손의 장비가 바뀔 때, 죽음, 래그돌, 세이브 불러오기.
- `view`: 유지할 시점(`third` 3인칭, `first` 1인칭, `both` 둘 다). 동작이 재생된 시점에서 잡은 값을 다른 시점에 옮겨 쓰므로, 그 동작에 1인칭 HKX가 없어도 1인칭에서 유지됩니다.
- 왼손은 바닐라 보정(`DW_ShieldAdjustment`)이 Shield 뼈를 덮어써서, Left Hand Equipment Overhaul 2.0 이상이 있어야 보입니다. 왼손 역수 HKX는 기본 자세 기준으로 만들고 0초에 `Adjustment_Additive` 주석을, 풀기 동작 끝에 `Adjustment_Off` 주석을 넣습니다. 다른 시점으로 옮긴 왼손 유지에는 Animation Injector가 그 시점에 `Adjustment_Additive`를 보내고, 유지가 끝나면 `Adjustment_Off`를 보냅니다.
- 등록 이벤트로도 씁니다: `<Event name="…"><Do op="gripHold" hand="right" view="both"/></Event>`. 그 이벤트 이름을 주석으로 보내는 HKX라면 우리 동작이든 다른 모드·바닐라·OAR 애니메이션이든 실행됩니다. HKX 주석 명령은 `AI.GripHold|right|third`, `AI.GripRelease|right|third`입니다.

## 이벤트로 공격 데이터 바꾸기

1.1.0. 공격 데이터는 엔진이 "이 공격이 무엇인지"를 읽는 값입니다(피해 배율·경직·파워어택 여부·어느 손 무기로 치는지·붙는 특전). 정하는 방법은 세 가지입니다.

| 상황 | 방법 |
|---|---|
| 동작 하나에 공격 데이터가 하나 | 동작의 `attack=` |
| 한 클립 안에서 손이 바뀜, 또는 OAR이 무브셋마다 클립을 바꿔 값이 달라야 함 | HKX 주석 `AI.AttackDataOn` |
| 여러 클립이 같은 값을 쓰고, 값을 XML 한 곳에서 관리하고 싶음 | 등록 이벤트 `attackDataOn` |

이름은 그 종족 공격 데이터의 이벤트 이름입니다(`attackStart`, `attackStartLeftHand`, `attackPowerStartInPlace`, `bashStart` …, 아래 「어떤 이름을 고를지」). 종족에 없는 이름이면 바꾸지 않고 로그에 그 종족이 가진 이름을 적습니다.

**동작의 `attack=`** (`<Action id="Power1" clip="…" attack="attackPowerStartInPlace">`)

- 동작이 재생을 시작할 때 넣고, 동작이 끝나면 넣기 전 값으로 되돌립니다.
- 콤보로 다음 동작이 이어지면 다음 동작의 값으로 바뀝니다. 앞 동작이 늦게 끝나도 다음 동작의 값은 건드리지 않습니다.
- 동작 중에 엔진이 바닐라 공격을 새로 시작해 값을 바꾸면 그때부터는 엔진의 값이고, 동작이 끝날 때 되돌리지 않습니다.
- 동작이 공격 이벤트를 바닐라 그래프에서 막았을 때(동작 중에 누른 공격 키를 전환이 가져간 경우 등)는 그 바닐라 공격이 재생되지 않으므로, 엔진이 그 이벤트용으로 써 넣은 값은 다음 갱신(타격 전)에 동작의 값으로 되돌립니다.

**HKX 주석** `AI.AttackDataOn|이름`, `AI.AttackDataOn|이름|초`, `AI.AttackDataOff`

```
0.10  AI.AttackDataOn|attackStartLeftHand|0.4
0.35  HitFrame
```

- `|초`는 주석이 나온 순간부터 그 값을 유지할 시간입니다. 위 예시는 클립 0.10~0.50초 동안 왼손 데이터를 쓰고, 0.50초가 지나면 끄는 주석 없이 저절로 끝납니다. 게임 시간으로 세므로 일시정지 중에는 줄지 않고, 슬로모션이면 그만큼 느리게 줍니다. 빼면 시간 제한이 없고, 붙여도 아래 조건이 먼저 오면 그때 끝납니다(「길어도 이만큼까지」).
- `AI.AttackDataOn`은 `HitFrame`보다 앞에, `AI.AttackDataOff`는 그 `HitFrame`보다 뒤에 둡니다. 엔진과 Precision은 맞는 순간의 값을 읽습니다.
- 동작의 `attack=`보다 우선합니다. 한 클립에서 여러 번 쓰면 그때마다 바뀝니다. 예: 오른손 → 왼손 → 오른손 3연타라면 두 번째 타격 앞에 `AI.AttackDataOn|attackStartLeftHand|0.3`을 넣습니다. 동작의 `attack=`이 오른손 값이면 세 번째 타격 때는 저절로 그 값으로 돌아와 있습니다.
- 끝나는 때(먼저 오는 것): `AI.AttackDataOff`, 그 주석을 보낸 클립이 끝나거나 끊길 때(끄는 주석이 없어도), `|초`가 지났을 때, 엔진이 바닐라 공격을 새로 시작해 값을 바꿨을 때. 끝나면 동작의 `attack=` 값으로, 동작도 끝났으면 바꾸기 전 값으로 돌아갑니다.

**등록 이벤트** `<Do op="attackDataOn" name="이름" duration="초"/>`, `<Do op="attackDataOff"/>`

```
<Event name="MyLeftSwing"><Do op="attackDataOn" name="attackStartLeftHand" duration="0.4"/></Event>
<Event name="MySwingEnd"><Do op="attackDataOff"/></Event>
```

- HKX에는 이벤트 이름(`MyLeftSwing`)만 넣고, 어떤 공격 데이터를 쓸지는 XML 한 곳에서 정합니다. 여러 클립·무브셋이 같은 값을 쓸 때 나중에 바꾸기 쉽습니다.
- `duration`은 주석의 `|초`와 같습니다(0~60초, 빼면 시간 제한 없음). 끝나는 때와 되돌아가는 값도 주석과 같습니다.
- 우리 동작이 아닌 애니메이션(다른 모드·바닐라·OAR)이 보낸 이벤트도 그 액터에 적용하고, 그 클립이 끝나면 되돌립니다.

**어느 손 무기로 치는지**: 엔진은 공격 데이터로 정합니다. 쌍수에서 왼손으로 휘두르는 클립(`weaponLeftSwing`)이라도 공격 데이터가 오른손 것이면 오른손 무기(와 그 마법부여)로 칩니다. 왼손 공격 데이터를 주면 왼손 무기로 칩니다. Precision을 쓰면 Precision이 휘두르기 주석(`weaponSwing`/`weaponLeftSwing`)이나 충돌 노드의 손으로 치므로 손은 클립대로이고, 공격 데이터의 나머지(피해 배율·경직·파워어택·특전)만 따릅니다.

### 어떤 이름을 고를지

공격 데이터 하나가 파워어택 여부(엔진이 `HitFrame`마다 깎는 파워어택 스태미나), 피해·경직, 손(Precision이 없을 때), 붙는 특전을 함께 정합니다. 일부만 따로 고를 수는 없습니다. 값은 바닐라 종족(`NordRace`) 기준입니다.

**손(무기와 그 마법부여)**: 오른손 이름마다 왼손 짝이 있습니다.

| 오른손 | 왼손 |
|---|---|
| `attackStart` / `attackStartSprint` | `attackStartLeftHand` / `attackStartSprintLeftHand` |
| `attackPowerStartInPlace` / `Forward` / `Backward` | `attackPowerStartInPlaceLeftHand` / `ForwardLeftHand` / `BackLeftHand` |
| `attackPowerStartLeft` / `Right` | `attackPowerStartLeftLeftHand` / `RightLeftHand` |
| `attackPowerStart_Sprint` | `attackPowerStart_SprintLeftHand` |
| `AttackStartH2HRight` / `attackPowerStartForwardH2HRightHand` (맨손) | `AttackStartH2HLeft` / `attackPowerStartForwardH2HLeftHand` |

**특전**: 바닐라 특전은 공격 데이터의 종류(`IsAttackType`)를 봅니다. 무기 종류 같은 나머지 조건은 특전마다 따로 있습니다.

| 종류 | 공격 데이터 | 붙는 특전 |
|---|---|---|
| Standing | `attackPowerStartInPlace`, `attackPowerStartDualWield`, `attackPowerStartH2HCombo` | Savage Strike, Devastating Blow, Dual Savagery |
| Forward (전방) | `attackPowerStartForward`, 맨손 전방 파워 | Dual Savagery |
| Forward (질주) | `attackPowerStart_Sprint`, `attackPowerStart_2HMSprint`, `attackPowerStart_2HWSprint` | Critical Charge, Great Critical Charge, Dual Savagery |
| Back | `attackPowerStartBackward` | Paralyzing Strike, Warmaster |
| Side | `attackPowerStartLeft`, `attackPowerStartRight` | Sweep |
| 없음 | 일반 공격 전부 | 없음 |

- 파워어택(위 표의 종류가 있는 것)은 피해 ×2·경직 1입니다. 예외: `attackPowerStartDualWield` 피해 ×1.5·스태미나 ×0.5, 맨손 전방 파워 경직 0.5, `attackPowerStartH2HCombo` 피해 ×1.
- 일반 공격은 피해 ×1·경직 0입니다. `attackStart`만 타격 각도가 50°(다른 것은 35°)라 Precision 없이 맞는 범위가 조금 넓습니다.
- 전방과 질주는 같은 Forward 종류입니다. Critical Charge·Great Critical Charge는 Forward에 더해 **맞는 순간 엔진이 그 액터를 질주 중으로 볼 때**(`IsSprinting`)만 붙습니다. 이름이 아니라 질주 상태를 보므로, 질주 데이터라도 질주 중이 아니면 붙지 않습니다.
- 동작이 재생되면 엔진은 질주 상태를 바로 끕니다. 그래서 런타임은 **질주 중에 시작한 동작**(시작 이벤트를 엔진이 보낸 순간이나 키를 누른 순간에 질주 중)의 타격을 계산하는 순간에만 그 액터를 질주 중으로 둡니다(1.1.0). 이동·스태미나·그래프는 질주로 보지 않습니다. 그 동작에서 전환으로 넘어간 다음 동작은 질주 중에 시작한 것이 아닙니다.
- 특전 오버홀 모드는 조건이 다를 수 있습니다.

## NPC의 공격 연계

1.1.0. 바닐라 NPC는 공격 클립의 `AttackWinStart`~`AttackWinEnd` 창에서 다음 공격(약공격 `attackStart`, 파워어택 `attackPowerStart…`)을 보냅니다. 다른 모드의 클립(예: MCO 무브셋)에는 이 창 대신 그 모드의 창 이벤트(`MCO_WinOpen`/`MCO_WinClose`)만 있어서, NPC가 창을 모른 채 클립이 끝날 때마다 한 번씩만 칩니다. 세 가지로 NPC의 공격을 잇습니다.

1. **바닐라 AI에게 창 알려 주기**: 그 모드의 창 이벤트에 `animEvent` 기능을 등록합니다. NPC의 전투 AI가 창 안에서 다음 공격을 보내고, 그 이벤트를 받는 전환이 이어 줍니다.
2. **NPC가 스스로 고르는 전환** `on="npc"`: 창이 열리면 런타임이 거리·각도·확률·상대 상태를 보고 바로 다음 동작으로 보냅니다. 바닐라 AI가 고르지 않는 연계(가까우면 파워어택 등)를 넣습니다.
3. **전투 시작** `<Start combat="npc">`: 공격 중이 아닌 NPC가 `every`초마다 이 시작을 확인합니다. 먼 거리에서 돌진 공격처럼 첫 공격을 고릅니다.

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="MyMoveset">
  <EventRegistry>
    <Event name="MCO_WinOpen"><Do op="animEvent" name="AttackWinStart"/></Event>
    <Event name="MCO_WinClose"><Do op="animEvent" name="AttackWinEnd"/></Event>
  </EventRegistry>
  <Start event="attackStart" block="attackStart" to="Attack1"/>
  <Start combat="npc" every="0.5" to="Dash">
    <Check kind="distance" measure="reach" compare="range" value="100" upper="300"/>
    <Check kind="chance" value="30"/>
  </Start>
  <Action id="Attack1" clip="Animations\MCO_attack1.hkx" attack="attackStart">
    <Transition to="Attack2" event="attackStart" from="event:MCO_WinOpen" until="event:MCO_WinClose">
      <Check kind="graphVariable" variable="MCO_nextattack" type="int" compare="eq" value="2"/>
    </Transition>
    <Transition to="Power1" on="npc" from="event:MCO_WinOpen" until="event:MCO_WinClose" cooldown="3">
      <Check kind="distance" measure="reach" compare="le" value="40"/>
      <Check kind="chance" value="25"/>
    </Transition>
  </Action>
  <Action id="Attack2" clip="Animations\MCO_attack2.hkx" attack="attackStart"/>
  <Action id="Power1" clip="Animations\MCO_powerattack1.hkx" attack="attackPowerStartInPlace"/>
  <Action id="Dash" clip="Animations\MyMoveset\Dash.hkx" attack="attackPowerStartForward"/>
</AnimationSet>
```

- 전투 시작은 전투 중이고, 살아 있는 전투 대상이 같은 셀에 있고, 무기를 꺼냈고, 공격 중이 아니고, 서 있고(넘어짐·경직·래그돌 아님), 우리 전신 동작을 재생하지 않는 NPC만 확인합니다. 그 상태로 `every`초(0.1~60, 기본 0.5)가 지나야 묻습니다. 그래서 공격한 직후에는 그만큼 쉬고 묻습니다. 조건의 상대는 그 NPC의 전투 대상입니다. 여러 전투 시작은 파일 순서대로 보고 처음 맞는 것 하나만 시작합니다. 키·이벤트·`target`·`block` 없이 쓰고, 일반 동작만 시작합니다.
- 바닐라 AI의 공격은 그대로 옵니다. 이벤트 시작과 전환이 예전처럼 받습니다.
- 동작이 끝나 빠져나가는 중(Exit가 지나 블렌드 중)에 그 동작을 시작하는 이벤트가 오면, 1.1.0부터는 바닐라 그래프로 보내지 않고 기다렸다가 빠져나간 뒤 시작합니다(최대 1초). 그전에는 그 이벤트가 바닐라 그래프로 가서 바닐라 공격이 나왔습니다.

## NPC 공격 신호의 결과를 다른 플러그인에서 받기 (API)

1.2.4. SKSE 플러그인이 NPC에게 `attackStart` 같은 이벤트를 보냈을 때, 그 신호가 어떻게 됐는지 알려 줍니다. NPC만 다루고 플레이어는 알리지 않습니다. 소스 저장소(주소는 `SOURCE.txt`)의 `api/AnimationInjectorAPI.h` 한 파일을 플러그인에 넣으면 되고(MIT), 따로 링크할 것은 없습니다. XML은 바꾸지 않아도 됩니다.

```cpp
void OnResult(const AnimationInjectorAPI::Result& r, void*) {
    // r.outcome: kStarted(시작), kBuffered(대기), kDropped(버림, 이유는 r.reason)
}
// kPostLoad 이후
if (auto* api = AnimationInjectorAPI::Request()) api->AddListener(&OnResult, nullptr);
// 메인 스레드: 같은 번호가 OnResult로 돌아옴
const auto id = api->Send(npc, "attackStart");
```

| 결과 | 뜻 |
|---|---|
| `kStarted` | 받아들임. `action`이 시작한 동작, `from`이 이어지기 전 동작 |
| `kBuffered` | 대기시킴. 전환 창이 아직 안 열렸거나 앞 동작이 빠져나가는 중. 뒤에 `kStarted`나 `kDropped`가 반드시 한 번 옴 |
| `kDropped` | 버림. 너무 이름, 창이 닫힘, 조건이 안 맞음, 쿨다운, 다른 공격이 먼저 나감, 대기하던 동작이 끊김, 그래프가 거부, 세이브 불러옴 중 하나 |

- 다른 플러그인이나 바닐라 AI가 보낸 신호도 `source`로 구분해 알리고, NPC가 `on="npc"`·`combat="npc"`로 스스로 고른 공격은 `kSelf`로 알립니다.
- 이벤트 이름은 XML에 적힌 것과 정확히 같아야 합니다. 예를 들어 파워어택은 `attackPowerStart`가 아니라 `attackPowerStartInPlace`입니다. 그 NPC에게 그 이름을 듣는 시작이나 전환이 없으면 `Send`가 0을 돌려줍니다.
- `vanilla`가 1이면 바닐라 그래프도 그 이벤트를 받은 것이라, 바닐라 공격이 나올 수 있습니다.
- `on="end"`처럼 동작이 끝나 저절로 이어지는 전환은 알리지 않습니다.

## 이동하면서 상체·팔만 (body)

`<Action>`에 `body`를 쓰면 그 동작은 상체나 한쪽 팔에만 재생되고, 다리는 이동 애니메이션 그대로라 **재생하는 동안 자유롭게 걷고 달릴 수 있습니다**(물약 마시기, 팔짱, 손 흔들기 같은 연출). 3인칭에서만 재생합니다.

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="WalkingIdles">
  <Start key="Num1" to="CrossArms"/>
  <Start key="Num2" to="Wave"/>
  <Action id="CrossArms" clip="Animations\MyMod\CrossArms.hkx" body="upper" loop="true">
    <Transition key="Num1" end="true"/>
  </Action>
  <Action id="Wave" clip="Animations\MyMod\Wave.hkx" body="rightArm" enter="0.2">
    <Exit blend="0.4"/>
  </Action>
</AnimationSet>
```

- `body`: `upper`(척추부터 위 전부), `rightArm`(오른쪽 쇄골~손가락, 오른손 무기·AnimObjectR), `leftArm`(왼쪽, 방패·AnimObjectL), `lower`(골반·다리, 1.1.1). 생략하면 지금처럼 전신 동작입니다.
- `upper`는 **서 있을 때는 HKX 전신 그대로**(다리·골반까지, HKX의 다리가 숙인 상체를 받칩니다), **움직이면 다리는 이동 애니메이션**이고 상체는 HKX 자세를 지킵니다. 출발하면 속도가 오르는 데 맞춰 다리가 이동 애니메이션으로 넘어가고, 멈추면 돌아옵니다. 잠행 중에는 늘 이동 애니메이션 다리입니다.
  - 움직이는 동안 상체는 이동 애니메이션의 앞뒤·좌우 흔들림을 받지 않고, 몸통이 진행 방향으로 도는 것(옆걸음 등)만 따라 돕니다. HKX가 COM을 기울여 만든 숙임은 HKX 다리가 받치던 것이라 이동 중에는 빠지고, 척추 자체의 숙임은 남습니다.
  - 상체와 골반의 방향 차이(옆으로 튼 자세 등)는 허리 한곳이 아니라 골반→Spine→Spine1→Spine2 세 관절에 고르게 나눕니다. 가슴의 방향은 그대로입니다. 서 있을 때는 HKX 전신 그대로입니다.
  - `facing="camera"`(상체 전용): 상체가 **화면이 보는 곳**을 향합니다. 활·석궁·마법 조준처럼 목표를 가리키는 동작에 씁니다.
    - 재생하는 동안 플레이어 몸이 카메라 방향으로 돕니다(초당 약 340°). 아직 따라가지 못한 차이와 옆걸음·뒷걸음으로 하체가 돈 각도는 상체가 되돌립니다(최대 90°).
    - 카메라의 위아래 각도만큼 상체가 숙거나 젖힙니다(최대 ±69°).
    - 좌우·위아래 모두 척추 세 뼈(Spine·Spine1·Spine2)가 나눠 받습니다. HKX는 플레이어 정면(+Y)을 조준하는 자세로 만듭니다.
    - 기본값 `facing="legs"`는 위의 하체 따라감입니다(차지·물약·우산처럼 자세를 몸에 싣는 동작). NPC는 `camera`여도 하체를 따라갑니다.
  - 팔(`rightArm`·`leftArm`)은 이동 애니메이션의 몸통을 따라갑니다: 입에 댄 손이 걸으며 움직이는 머리와 함께 움직입니다.
- `lower`(1.1.1)는 반대로 **골반·다리만 HKX**이고, 척추부터 위는 지금 그래프가 재생하는 것 그대로입니다(무기마다 다른 자세, OAR 무브셋, `<Locomotion>` 트리). 그래서 클립 하나가 모든 무기에 맞습니다. 예: 달리다 반대로 꺾는 제자리 디딤.
  - 이동하다 시작하면 재생하는 동안 상체는 시작할 때의 이동 애니메이션(속도·방향)을 이어 갑니다. 달리다 시작했으면 끝난 뒤 다시 가속하는 동안(최대 0.6초)에도 상체는 달리기 그대로입니다. 플레이어가 재생 중에 이동 키를 놓으면 상체의 이동 애니메이션이 속도와 함께 느려져 멈춘 뒤, NPC는 끝난 뒤 움직이지 않으면 대기 자세로 갑니다(1.1.3).
  - 가슴은 그래프의 방향을 지키고, HKX 골반과의 방향 차이는 골반→Spine→Spine1→Spine2 세 관절에 고르게 나눕니다. 팔·손·무기는 그래프 것 그대로입니다.
  - 재생하는 동안 액터는 **이 HKX의 AMR 주석**(`animmotion`·`animrotation`)으로 움직이고 이동 키로는 움직이지 않습니다. 들어오는 동안은 시작할 때의 이동 속도를 이어 가다가 들어오는 만큼 이 HKX의 움직임으로 바뀌고, 빠지기 시작하면 전신 동작처럼 바로 이동 키로 움직입니다(다리 자세만 `<Exit blend>` 동안 섞임). 주석이 없는 HKX는 그 자리에 섭니다.
  - 이동 애니메이션이 내는 발소리(`Foot…`로 시작하는 이벤트)는 가중치 절반 이상에서 막고, 이 HKX의 주석에 있는 것만 냅니다.
  - 잠행 중에는 시작하지 않습니다(HKX의 선 다리가 웅크린 자세를 폅니다). `facing`은 쓰지 않습니다.
  - 재생 중 그래프가 이동을 떠나 다른 상태로 가면(다른 모드의 회피·바닐라 idle처럼 **한 번 재생하는 클립**이 켜지면) 그 순간 0.2초 안에 빠집니다. 어느 모드가 그 상태로 보냈는지는 따지지 않습니다(1.1.8).
  - 끝: `<Exit at>` 시각(기본 클립 끝 0.05초 전, 하체는 전신 동작과 달리 `blend`로 앞당기지 않음)에 빠지기 시작해 `<Exit blend>` 동안 클립의 마지막 자세를 유지하며 이동 애니메이션으로 돌아갑니다. 상체·팔 동작은 `<Exit at>` 시각에 다 빠지도록 그 전에 빠지기 시작합니다.
  - `<MoveCancel at="초" blend>`(하체만, 플레이어만): 그 클립 시각부터 이동 키를 누르고 있거나 누르면 바로 빠지기 시작하고(`blend` 동안, 없으면 `<Exit blend>` 동안) 키로 다시 움직입니다. 클립의 마무리 자세가 달리기를 기다리게 하기엔 긴 전환에 씁니다: `<MoveCancel at="0.7"/>`. `at`은 클립 시작부터의 초입니다(이벤트·끝 기준은 안 됨).
  - `<Rotate from until>`(하체만): 그 구간에 몸이 돌 수 있습니다. 전신 동작과 같습니다(하체 동작이 액터를 움직이는 동안에는 전신 동작처럼 회전이 잠깁니다). `from`·`until`이 없으면 클립 전체입니다. `locked`는 쓰지 않습니다.
- 상체 하나와 양팔은 동시에 재생할 수 있습니다(예: 상체 팔짱 + 오른팔 손 흔들기는 오른팔이 이깁니다). 하체는 맨 아래 층이라 하체 동작 위에서도 상체·팔 동작이 그 부위를 가집니다. 같은 부위에 새 동작이 오면(시작이든 전환이든) 지금 동작에서 새 동작으로 바로 교차합니다(새 동작의 `enter` 시간).
- 끝: 한 번 재생이면 클립 끝(`<Exit at>`), `loop="true"`면 끝내기 전환(`<Transition key end="true">`)이나 다른 전환, `maxHold`. 부위 반복 동작의 `maxHold`는 쓴 경우에만 있고, 차지 종료 전환(`on="release"`)이 있으면 쓰지 않아도 기본 3초입니다. 들어오고 빠지는 시간은 `enter`·`<Exit blend>`(기본 0.3초).
- 저절로 끝나는 경우: 공격, 막기, 무기 꺼내기·넣기, 시전, 점프·공중, 전력질주 시작, 전신 동작 시작, 래그돌·쓰러짐·가구·탈것·수영, 1인칭 전환, 죽음.
- 전력질주 중에 시작하면 전력질주를 멈추고(달리기로) 재생합니다. 전력질주 키를 계속 누르고 있어도 다시 누르기 전에는 전력질주로 돌아가지 않습니다. NPC는 전력질주 중이면 시작하지 않습니다.
- 쓸 수 있는 것: `loop`·`maxHold`, `enter`, `<Exit at blend>`, `<Do at>`(시각 기능), 시작(`<Start>`의 키·이벤트·조건 카드), 그리고 전신 동작과 같은 `<Transition>`: 키·이벤트·누르는 방식(`press`), 끝나면(`on="end"`), 차지 종료(`on="release"`), 끝내기(`end="true"`), 조건 카드. 부위 동작과 전신 동작은 서로 전환할 수 있습니다(아래 차지). HKX 주석은 다른 동작처럼 이벤트가 됩니다(AnimObject도).
- 쓸 수 없는 것: `<Pair>`, `rig`(크리처), `view="first|both"`, `otherView` `air` `attack` `block`, `<Rotate>`(하체는 위처럼 가능) `<IFrame>` `<HyperArmor>` `<TimeScale>` `<Cost>` `<MoveCancel>`(하체는 위처럼 가능) `<QTE>` `<Camera>`, 이동 전환(`on="move"`, 이동하면서 재생하므로), 부위 동작에 들어가거나 나오는 전환의 `blend`(도착 동작의 `enter`로 이어집니다), 페어와 부위 동작 사이의 전환, QTE 결과·`partnerTo`가 부위 동작을 가리키는 것.
- 상체 HKX에 `FootLeft`·`FootRight` 주석을 넣지 마세요. 발소리는 이동 애니메이션이 냅니다.

### 부위 동작으로 차지

차지의 세 동작(시작·차지 중·릴리즈)은 각각 부위를 따로 정합니다. 시작과 차지 중을 상체로 두면 **걸으면서 차지**하고, 릴리즈를 전신으로 두면 멈춰 서서 내지릅니다.

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="WalkingCharge">
  <Start key="G" press="hold" to="ChargeStart"/>
  <Action id="ChargeStart" clip="Animations\MyMod\ChargeStart.hkx" body="upper">
    <Transition to="ChargeHold" on="end"/>
  </Action>
  <Action id="ChargeHold" clip="Animations\MyMod\ChargeHold.hkx" body="upper" loop="true" maxHold="4">
    <Transition to="ChargeRelease" on="release"/>
  </Action>
  <Action id="ChargeRelease" clip="Animations\MyMod\ChargeRelease.hkx"/>
</AnimationSet>
```

- 같은 부위로 이어지면(시작 → 차지 중) 상체가 끊기지 않고 교차합니다. 시간은 도착 동작의 `enter`(기본 0.3초)입니다.
- 부위 → 전신(차지 중 → 릴리즈): 전신 동작이 시작되고 상체는 릴리즈의 `enter` 시간 동안 빠집니다.
- 전신 → 부위: 전신 동작이 자기 `<Exit blend>`로 빠지는 동안 부위 동작이 들어옵니다.
- 다른 부위로 가면(상체 → 오른팔) 지금 부위는 빠지고 새 부위가 들어옵니다.
- `maxHold`는 시작 키를 누른 때부터 셉니다(전신 차지와 같음). 지나면 키를 뗀 것으로 보고 릴리즈합니다.
- 차지 중에 공격·막기·점프 등이 오면 부위 동작은 그대로 끝나고 릴리즈하지 않습니다.

### 동작 중 이동 애니메이션 바꾸기 (OAR 신호)

`signal`을 쓴 동작이 재생되는 동안 그 액터의 그래프 변수 `bAI_<신호 이름>`이 true가 됩니다. Open Animation Replacer(OAR) 하위 모드가 이 변수를 조건으로 걷기·달리기 파일을 바꾸면, 차지하는 동안 차지 걸음으로 걷는 식의 **동작 전용 이동 세트**를 그래프를 늘리지 않고 쓸 수 있습니다.

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="MyBow">
  <Start key="G" press="hold" to="ChargeStart"/>
  <Action id="ChargeStart" clip="Animations\MyBow\ChargeStart.hkx" body="upper" signal="MyBow_Charge">
    <Transition to="ChargeHold" on="end"/>
  </Action>
  <Action id="ChargeHold" clip="Animations\MyBow\ChargeHold.hkx" body="upper" loop="true" maxHold="4" signal="MyBow_Charge">
    <Transition to="ChargeRelease" on="release"/>
  </Action>
  <Action id="ChargeRelease" clip="Animations\MyBow\ChargeRelease.hkx" body="upper" signal="MyBow_Charge"/>
</AnimationSet>
```

- 이 예에서는 세 동작이 모두 `bAI_MyBow_Charge`를 켭니다. 같은 신호의 동작끼리 이어지는 동안은 끊기지 않고 true이고, 마지막 동작이 끝나면 false입니다.
- 이름: 영문·숫자·`_` 1~32자. 일반 동작(`<Action>`, 전신·부위)에 씁니다. 페어와 크리처 동작에는 쓸 수 없습니다.
- 이름은 모든 모드가 함께 씁니다: 다른 모드가 같은 이름을 쓰면 한 변수가 되어, 그 모드의 동작에도 켜집니다. 모드 이름을 앞에 붙이세요(예: `MyBow_Charge`).
- 켜지는 때: 전신 동작은 재생 중(빠지는 블렌드에 들어가면 꺼짐), 부위 동작은 들어오는 중·재생 중·같은 부위에서 다음 차례를 기다리는 중.
- 꺼지는 때: 끝나는 길이 무엇이든(끝·키 떼기·다른 동작으로 전환·피격·경직·래그돌·죽음, 위의 「저절로 끝나는 경우」 등) 그 프레임에 꺼집니다. 불러오기는 모든 신호를 false로 시작합니다.
- 단계마다 다른 이동 세트를 쓰려면 이름을 나눕니다(예: 시작·차지 중은 `MyBow_Charge`, 릴리즈는 `MyBow_Shot`).
- 비용: 신호 하나가 캐릭터 그래프에 Bool 변수 하나입니다. 런타임은 신호 동작이 시작한 액터만 보고, 값이 바뀔 때만 씁니다.
- 막기·질주처럼 바닐라 상태는 신호가 필요 없습니다. OAR의 자체 조건(IsBlocking 등)을 쓰세요.

OAR 하위 모드 `config.json`(그 폴더에 바꿀 이동 HKX를 같은 이름으로 넣습니다):

```json
{
  "name": "MyBow Charge Walk",
  "priority": 2000000001,
  "interruptible": true,
  "hasCustomBlendTimeOnInterrupt": true,
  "blendTimeOnInterrupt": 0.2,
  "conditions": [
    {
      "condition": "CompareValues",
      "Value A": { "graphVariable": "bAI_MyBow_Charge", "graphVariableType": "Bool" },
      "Comparison": "==",
      "Value B": { "value": 1.0 }
    }
  ]
}
```

- `interruptible`을 켜야 걷던 중에 신호가 바뀌어도 바로 바뀝니다(OAR이 재생 중인 클립의 조건을 매 프레임 다시 봅니다). `blendTimeOnInterrupt`가 바뀌는 시간입니다.
- 여성 캐릭터의 맨손 이동은 `female\` 폴더의 파일(`female\mt_walkforward.hkx` 등)을 재생합니다. 여성도 바꾸려면 하위 모드 폴더에 `female\` 폴더를 두고 같은 이름으로 넣으세요.

## 크리처 동작

`<Action>`에 `rig`를 쓰면 그 크리처가 혼자 재생하는 동작이 됩니다. 예: `<Action id="Howl" rig="wolf" clip="animations\MyMod\howl.hkx">`.

- `rig`: `wolf` `bear` `sabrecat` `troll` `draugr` `werewolf` `vampirelord` 등 크리처 이름(페어의 `FindPartner rig`와 같은 목록). 생략하면 사람(`character`)입니다. 같은 폴더·골격을 쓰는 크리처는 함께 재생합니다(`wolf`와 `dog`, `draugr`와 `skeleton`): 한쪽만 원하면 종족 조건으로 거릅니다. 에디터는 HKX를 보고 이 값을 스스로 씁니다.
- `clip`: 크리처 동작은 **그 크리처 폴더 기준**입니다(늑대는 `meshes\actors\canine\`, 곰은 `meshes\actors\bear\`). 사람 동작은 지금처럼 `meshes\actors\character\` 기준입니다.
- 시작: 크리처가 보내는 이벤트로 `<Start event="…" to="…">`. 키·게임 조작 시작은 플레이어가 늑대인간·뱀파이어 군주일 때 그 크리처 동작을 재생합니다. 시작이 고른 동작의 `rig`가 그 액터와 다르면 시작하지 않으므로 한 파일에 사람 동작과 크리처 동작을 함께 둘 수 있습니다.
- 쓸 수 있는 것: `loop`, `enter`, `<Exit>`, 같은 `rig` 동작으로의 `<Transition>`, `<Rotate>` `<IFrame>` `<HyperArmor>` `<MoveCancel>` `<Cost>`, 시각 기능(`<Do at>`)과 이벤트 기능, 액터 공통 조건, `block`.
- 사람 동작에만 쓰는 것: `view` `otherView` `air` `attack`, `<QTE>` `<Camera>` `<CarryRelease>`, `<Do op="hide|show|fireArrow">`. 다른 스켈레톤 계열의 동작으로 가는 `<Transition>`도 쓸 수 없습니다.

### 크리처가 시작하는 페어

`<Pair>`에 `rig`를 쓰면 그 크리처가 시작하는 쪽(가해자)입니다(크리처의 킬무브). 상대는 사람만 됩니다(`FindPartner rig`를 쓰지 않거나 `character`).

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="WolfKill">
  <Start event="NPCWolfAttackA" block="NPCWolfAttackA" target="combatTarget" to="WolfPounce"/>
  <Pair id="WolfPounce" rig="wolf" clip="animations\MyMod\WolfPounce.hkx">
    <FindPartner range="200" angle="90"/>
    <Exit blend="0.3"/>
  </Pair>
</AnimationSet>
```

- `clip`: 사람이 시작하는 페어와 같이 **사람 폴더 기준**입니다(`meshes\actors\character\`). 두 역할이 든 HKX 하나를 양쪽이 함께 읽습니다. 역할도 같습니다: 시작하는 크리처가 `NPC` 쪽, 상대 사람이 `2_` 쪽입니다.
- 같은 폴더·골격의 크리처도 시작합니다(`wolf`면 개도).
- 쓸 수 없는 것: 크리처 동작에서 막힌 것 전부, `<Carry>`, 크리처끼리의 페어. 전환(`<Transition to>`)은 같은 스켈레톤 계열의 동작으로, `partnerTo`는 사람 동작으로만 갑니다.

## 페어

두 사람이 함께 하는 동작은 `<Pair>`로 씁니다. HKX는 두 역할(시작한 사람과 상대)이 함께 든 페어 HKX 하나입니다. 전투 중에 F를 누르면 앞에 있는 상대와 페어를 시작합니다.

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="MyGrab">
  <Start key="F" gamepad="LB" cooldown="1" to="Throw">
    <Check kind="actorStatus" option="combat"/>
  </Start>
  <Pair id="Throw" clip="Animations\MyGrab\Throw.hkx">
    <FindPartner range="150" angle="60"/>
    <Exit blend="0.4"/>
  </Pair>
</AnimationSet>
```

- `<FindPartner range angle>`: 앞쪽 몇 거리·몇 도 안의 상대를 찾습니다(기본 150·60).
- 다른 모드가 보내는 이벤트로 시작하려면 `<Start event="이름" target="combatTarget" to="…">`처럼 씁니다.
- 이벤트 시작은 그 이벤트를 보낸 액터 본인에게 재생합니다(플레이어든 NPC든). 한쪽만 쓰려면 시작에 공통 조건 `<Check kind="actorType" option="player"/>`(또는 `npc`)을 겁니다. 1.1.0까지의 `actor` 속성은 읽고 무시합니다(둘 다).
- 바닐라 동작을 바꾸려면 그 이벤트로 시작하고 같은 이벤트를 `block`에 씁니다. 예: 막았을 때 `<Start event="blockHitStart" block="blockHitStart" to="…">`. 시작할 수 있을 때만 바닐라 그래프에 그 이벤트가 가지 않고 이 동작이 재생됩니다(`chance` 조건이 있으면 막지 않음). 바닐라 경직 중이라는 이유(`actorStatus="staggered"`에 `not="true"`) 하나로 시작하지 못할 때도 그 이벤트는 바닐라 그래프에 가지 않고, 아무것도 재생되지 않습니다(1.2.2). NPC가 보낸 이벤트도 같습니다. `<Action block="…">`은 그 동작이 재생되는 동안 막고, 키·조작 시작의 `block`은 플레이어에게만 적용됩니다.
- 재생 중인 동작에 같은 이벤트의 `<Transition event>`가 있으면 그 이벤트는 전환이 받고, 같은 이벤트의 `<Start>`는 시작하지 않습니다(키와 같은 규칙). 구간이 열리기 전이면 선입력으로 기억했다가 열릴 때 전환하고, 닫힌 뒤에는 아무것도 하지 않습니다. 그 `<Start>`가 같은 이벤트를 `block`에 쓰고 조건에 맞는 동작이 있으면, 이 이벤트는 바닐라 그래프에도 가지 않습니다. 시작이 고른 동작이 이미 재생 중일 때도 같습니다(1.2.3, `chance` 조건이 있어도 적용). 예: 막기 피격 동작 안의 `<Transition event="blockHitStart" from="0.1">`로 연속 막기.
- 조건에 `subject="partner"`를 붙이면 상대를 검사합니다. 누구를 검사해도 같은 조건(`chance` `gameHour` `weather` `global` `movementDirection` `space` `ground` `heldTime` `held`)에는 붙일 수 없습니다.
- 페어는 기본으로 3인칭에서 재생됩니다(1인칭에서 시작하면 3인칭으로 바뀌었다가 끝나면 돌아옵니다). `<Pair view="both">`이고 1인칭 HKX(`_1stPerson` 아래 같은 경로)가 있으면, 플레이어가 1인칭일 때 1인칭으로 재생합니다. `view="first"`는 1인칭에서만 시작하는 페어로, 1인칭 HKX 하나만 있으면 됩니다(페어 HKX에 두 역할이 다 들어 있어 상대도 그 파일로 재생합니다. 없으면 시작하지 않음). `both`는 3인칭 HKX와 1인칭 HKX가 둘 다 필요합니다. 운반은 3인칭만 됩니다. 재생 중 한쪽이 죽거나 래그돌이 되면 페어는 끝납니다. 단, 페어가 스스로 상대를 놓아준 경우는 예외입니다. 페어 HKX의 `2_KillActor` 주석이 상대를 죽였거나(1.0.8 이상), 페어 자신의 래그돌 기능(상대의 `op="ragdoll"` 이벤트·시각 기능)이 상대를 날린 경우(1.1.7 이상)에는 바닐라 킬무브처럼 상대만 애니메이션에서 빠지고, 시작한 쪽은 자기 클립을 끝까지 재생합니다. 그 뒤의 `NPCEndAnimatedCamera`·`NPCPairEnd`나 무기 `show` 같은 주석도 그대로 옵니다. 페어 밖에서 맞아 래그돌이 되면 예전처럼 끝납니다. 페어 안의 무적·경직 저항 등은 `<Do at op="iframeOn">`처럼 시각 기능으로 씁니다.

### 운반 래그돌

운반(`<Carry target="physics">`)으로 들린 대상이 물리로 흔들리는 방식은 들기 동작마다 파일 하나로 정합니다. 위치는 그 동작 XML 옆의 `Ragdoll\<들기 동작 id>.xml`입니다(예: `Grapple\Grapple.xml`의 `GrappleCarryLift` → `Grapple\Ragdoll\GrappleCarryLift.xml`). 게임은 대상을 들 때마다 이 파일을 다시 읽으므로, 게임을 켠 채 고쳐도 다음 들기부터 반영됩니다. 파일이 없거나 오류가 있으면 게임 원래 래그돌 값(바닐라)으로 움직입니다(오류는 로그에 남고, 검사기는 동작 XML을 검사할 때 이 파일도 검사합니다). 에디터의 운반 항목에서 만들 수 있습니다.

```xml
<?xml version="1.0" encoding="utf-8"?>
<Ragdoll rig="character" version="1">
  <Motion follow="1" gravity="4" drag="10" spin="10" inertia="10"/>
  <Body bone="NPC COM [COM ]" simulate="false"/>
  <Body bone="NPC Spine2 [Spn2]" simulate="false"/>
  <Body bone="NPC L Thigh [LThg]" simulate="true" cone="40" twist="-15 15"/>
</Ragdoll>
```

| 요소 | 속성 |
|---|---|
| `<Ragdoll>` | `rig`(들기 대상의 리그, 다르면 쓰지 않음) `version="1"` |
| `<Motion>` | `follow`(운반자 속도 변화를 몸에 바로 주는 몫 0~1) `gravity`(중력 배율 1~4) `drag`(공기 저항 0~10) `spin`(회전 저항 0~10) `inertia`(회전 관성 배율 1~10) `friction`(관절 마찰 0~100, 쓰지 않으면 바닐라) |
| `<Body bone>` | 래그돌 몸체가 붙은 뼈마다 하나. `simulate`(false면 스스로 흔들리지 않음: 위 몸체가 물리로 흔들리면 그 관절을 처음 각도로 고정해 함께 움직이고, 위가 모두 물리 끔이면 들기 자세를 따라감), 그 몸체만의 `drag` `spin` `gravity` `inertia` `friction`, 위 몸체와의 관절 제한 `cone`(0~180도) `plane` `twist`(「최소 최대」 도), 관절 축 `swingFrom`(뼈 이름). 쓰지 않은 관절 값은 바닐라 관절 그대로입니다 |

## QTE

동작 도중 화면에 QTE를 띄우고, 결과에 따라 다른 동작으로 넘어갑니다.

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="MyQte">
  <Start key="H" to="Struggle"/>
  <Action id="Struggle" clip="Animations\MyQte\Struggle.hkx">
    <QTE id="Escape" at="0.5" key="E" gamepad="A" type="rapidPress" pressCount="8">
      <Success to="EscapeWin"/>
      <Failure to="EscapeLose"/>
    </QTE>
  </Action>
  <Action id="EscapeWin" clip="Animations\MyQte\Win.hkx"/>
  <Action id="EscapeLose" clip="Animations\MyQte\Lose.hkx"/>
</AnimationSet>
```

- `type`: `splitArc` `timingBar` `rotatingNeedle`(타이밍 맞추기), `holdRelease`(누르고 있다가 떼기), `rapidPress`(연타, `pressCount`), `keySequence`(키 순서).
- 결과는 `<Success>` `<Failure>` `<Perfect>`이고, 각각 `to`(다음 동작)나 `event`(보낼 이벤트)를 씁니다.
- 같은 순간에 QTE 두 개를 띄우려면 `channel`을 다르게 씁니다. 같은 채널이면 먼저 온 하나만 뜹니다.

## 키 이름

- 키보드(`key`): `A`~`Z`, `0`~`9`, `F1`~`F12`, `Space` `Enter` `Tab` `Esc` `Backspace` `LShift` `RShift` `LCtrl` `RCtrl` `LAlt` `RAlt` `CapsLock` `Up` `Down` `Left` `Right` `Home` `End` `PageUp` `PageDown` `Insert` `Delete` `Num0`~`Num9` `NumEnter` `NumPlus` `NumMinus` `NumMul` `NumDiv` `NumDot` `Minus` `Equals` `LBracket` `RBracket` `Semicolon` `Apostrophe` `Grave` `Backslash` `Comma` `Period` `Slash`, 마우스 `Mouse1`~`Mouse7` `MouseWheelUp` `MouseWheelDown`
- 게임패드(`gamepad`): `A` `B` `X` `Y` `LB` `RB` `LT` `RT` `LS` `RS` `Start` `Back` `Up` `Down` `Left` `Right`
- 게임 동작(`control`, `key`·`gamepad` 대신): `jump` `sprint` `sneak` `activate` `readyWeapon` `shout` `rightAttack` `leftAttack` `togglePOV` `run` `toggleRun` `autoMove` `wait` `favorites` `tweenMenu`. 플레이어의 키 설정을 따라가고, 그 키로 동작이 시작되면 게임의 원래 행동(실제 점프 등)은 일어나지 않습니다. `key`·`gamepad`로 쓴 키가 게임 동작에 묶여 있을 때도 같습니다(1.1.0): 예를 들어 `key="Mouse1"`(오른손 공격)로 시작하면 오른손 지팡이가 함께 시전되지 않습니다.

키 이름은 물리 키 기준이라 한/영 입력 상태와 상관없습니다.

### 누름 종류 (`<Start press>`, `<Transition press>`)

| `press` | 시작하는 순간 |
|---|---|
| `down` (기본) | 누르는 순간. 기다리지 않습니다 |
| `tap` | 짧게 눌렀다 뗀 순간. 같은 키에 `double`도 있으면 두 번째 누름을 기다리는 시간이 지난 뒤 |
| `double` | 빠르게 두 번 누를 때, 두 번째로 누르는 순간. 두 번째를 길게 눌러도 `double`입니다 |
| `hold` | 누른 채 기준 시간을 넘기는 순간. 떼기를 기다리지 않습니다 |

- 기준 시간은 `AnimationInjector.ini`의 `[Input]`: `fPressHoldTime`(이보다 짧으면 `tap`, 길면 `hold`, 기본 0.2초), `fPressDoubleWindow`(첫 누름을 뗀 뒤 두 번째 누름까지, 기본 0.25초).
- 키는 그 키에 걸린 종류만큼만 기다립니다. 누르는 순간 조건(이동 방향 등)을 읽어, 시작할 수 있는 종류가 없으면 기다리지 않습니다. 이동 방향은 처음 누른 순간의 값입니다.
- 같은 키의 `down` 시작을 먼저 시도하고, 그 동작이 시작되면 그 누름은 거기서 끝납니다.
- 게임 동작(`control`, 또는 게임 동작에 묶인 `key`·`gamepad`)의 누름 가운데 어떤 시작도 가져가지 않은 것은 게임에 돌려줍니다. 기다린 만큼 늦게 일어납니다. 예: `<Start control="jump" press="tap" to="Dodge"/>`는 짧게 누르면 닷지, 길게 누르면 원래 점프.
- 메뉴를 여는 게임 동작(`wait` `favorites` `tweenMenu`)은 누르는 순간 메뉴가 열려 `down`만 씁니다.

**전환의 누름 종류 (1.0.8 이상)**: 키 전환(`<Transition key|gamepad|control>`)에도 같은 `press`를 씁니다. 재생 중인 동작이 자기 전환 키를 시작 입력과 같은 방식으로 가립니다.

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="MyDodge">
  <Start key="LAlt" press="double" to="Roll"/>
  <Action id="Roll" clip="Animations\MyDodge\Roll.hkx">
    <Transition to="Roll2" key="LAlt" press="double" from="0.3"/>
    <Transition to="Step" key="LAlt" press="tap" from="0.3"/>
    <Transition to="Step" key="LAlt" press="hold" from="0.3"/>
  </Action>
  <Action id="Roll2" clip="Animations\MyDodge\Roll2.hkx"/>
  <Action id="Step" clip="Animations\MyDodge\Step.hkx"/>
</AnimationSet>
```

- 같은 키에 종류마다 전환 하나를 둘 수 있습니다. `down`(기본)은 누르는 순간 먼저 나가므로 같은 키에서 다른 종류와 함께 쓸 수 없습니다(`tap`을 쓰세요).
- `event`·`on` 전환에는 쓰지 않습니다.
- 기다리는 시간은 시작과 같습니다: `tap`은 뗄 때(같은 키에 `double`이 있으면 두 번째 누름을 기다린 뒤), `hold`는 기준 시간, `double`은 두 번째로 누르는 순간.
- 조건 카드의 이동 방향은 처음 누른 순간의 값입니다(판정이 끝날 때 이동키를 뗐어도).
- 동작이 끝나 가는 중이거나(종료 블렌드) 판정 도중 끝나면, 그 누름은 판정된 종류로 그 키의 `<Start>`에 넘어갑니다. `tap`·`hold`를 받는 시작이 없으면 `down` 시작으로 갑니다.

## 이동 (Locomotion)

`<Locomotion>`은 바닐라 이동 블렌드를 다듬고, 바닐라에서 다른 무기의 이동을 빌려 쓰는 무기에 전용 이동을 줍니다. 걷기·달리기를 속도로 섞는 바닐라 블렌드(칸·가중치·재생 빠르기)는 `<Walk>`나 `<Run>`을 쓸 때만 바뀝니다(아래 「걷기·달리기 따로 재생」).

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="LocomotionRework">
  <Locomotion>
    <Tree weapon="2HW" use="own"/>
    <Tree weapon="H2H" use="own"/>
  </Locomotion>
</AnimationSet>
```

- `<Locomotion/>`만 적어도 모든 무기 상태에 적용됩니다. 숫자를 적는 것은 `<Walk>`, `<Run>`, `<Start>`뿐입니다.
- 멈출 때 방향 유지: 바닐라는 멈추는 동안 방향 값이 바뀌어 정지 블렌드가 다른 방향 애니메이션으로 쓸립니다. `<Locomotion>`이 있으면 멈추는 동안 마지막으로 움직이던 방향을 유지합니다.
- 반대 방향 전환의 교차 블렌드(아래 「반대 방향 전환」).
- 걷는 중 방향 전환: 엔진은 걸을 때도 방향 값을 0.08초 안팎에 바꿔 방향 블렌드가 끊긴 듯 넘어갑니다. `<Locomotion>`이 있으면 걷는 속도(초당 60~200)에서는 방향 블렌드가 방향 값을 0.15초 시간 상수로 따라갑니다(45° 전환이 0.45초 안에 거의 끝남). 달리기·출발·정지·반대 방향 전환은 그대로입니다.
- `<Except set="…"/>`(`<Locomotion>`의 자식, 세트마다 하나): 그 무기 상태는 방향 유지와 교차 블렌드 없이 바닐라 그대로 둡니다. `set`은 `1HM`(한손·맨손 뽑음) `2HM`(양손검) `2HW`(양손 도끼·망치) `H2H`(맨손) `Bow` `CrossBow` `Magic`(마법 준비) `MagicCast`(시전하며 이동) `Sheathed`(무기 넣음) `Sneak`(잠행), 막기 중 이동은 `Block1HM`(한손·맨손·마법) `Block2HM`(양손) `Block2HW` `BlockH2H` `BlockBow`(활·석궁) `BlockSneak`입니다. `2HW`·`Block2HW`·`H2H`·`BlockH2H`는 그 무기의 `<Tree use="own">`이 있을 때만 있습니다.
- 바닐라 클립과 파일은 고치지 않으므로 OAR로 교체한 애니메이션을 그대로 따릅니다. 같은 그래프를 쓰는 NPC에도 적용됩니다.
- `<Tree weapon="…" use="…"/>`(`<Locomotion>`의 자식, 무기마다 하나): 바닐라에서 다른 무기의 이동 트리를 빌려 쓰는 무기에 전용 이동을 줍니다. 그런 무기는 둘입니다.
  - `weapon="2HW"`(양손 도끼·망치): 바닐라는 다리만 2HM 방향 블렌더이고 팔은 방향 없는 걷기/달리기 블렌드입니다. `use="2HM"`은 이동과 잠행 이동 모두 양손검(2HM) 것을 씁니다(도끼·망치를 이동 중에 대검처럼 쥡니다). `use="own"`은 2HM과 같은 구조의 2HW 전용 트리를 만듭니다. 잠행은 2HM처럼 다리는 잠행, 상체는 이 트리입니다.
  - `weapon="H2H"`(맨손): 바닐라는 한손 무기와 같은 트리를 그대로 씁니다. `use="own"`은 그 트리를 복사한 맨손 전용 트리를 만들고 맨손 상태만 그쪽을 쓰게 합니다. 한손 무기는 그대로입니다. 맨손 잠행은 무기 공통 잠행 트리라 바뀌지 않습니다.
  - `use="own"`의 파일: 전용 트리의 각 칸은 원래 파일 이름의 앞머리를 바꾼 `meshes\actors\character\animations\2HW_<이름>.hkx`(2HM 파일 기준, 예: `2HW_RunForward.hkx`) 또는 `H2H_<이름>.hkx`(1HM 파일 기준, 예: `H2H_RunForward.hkx`)가 있으면 그 파일을, 없으면 원래 파일을 재생합니다. 발 동기와 발소리는 파일 안의 `FootLeft`·`FootRight` 주석을 쓰므로 파일마다 두 주석이 모두 있어야 합니다.
  - 발 맞추기: 전용 파일은 원래 파일의 칸에서 같은 재생 빠르기로 바닐라처럼 다른 칸과 섞입니다. 섞인 칸들은 주기 길이를 맞춰 함께 재생하므로, 발이 맞으려면 파일의 **발 속도**(디딘 발이 뒤로 밀리는 속도)와 **주기 길이**(왼발·오른발 한 번씩)를 둘 다 원래 파일과 같게 만듭니다. 한쪽만 같으면 섞이는 동안 발이 미끄러집니다. `<Walk>`·`<Run>`으로 혼자 재생하는 파일은 이 규칙 대신 선언한 속도에 맞춥니다. 원래 파일의 발 속도(게임 단위/초)와 길이(초)는 아래와 같습니다.

    | 원래 파일 | 앞 | 앞 대각(오른·왼) | 옆(오른·왼) | 뒤 대각(오른·왼) | 뒤 |
    |---|---|---|---|---|---|
    | 1HM 걷기 | 58.5 · 1.567 | 56.8 · 1.500 / 54.7 · 1.500 | 52.8 · 1.467 / 52.9 · 1.500 | 38.7 · 2.067 / 44.8 · 1.767 | 45.5 · 1.767 |
    | 1HM 달리기 | 351 · 0.633 | 351 · 0.633 | 351 · 0.633 | 285.2 · 0.667 | 285.2 · 0.667 |
    | 2HM 걷기 | 58.5 · 1.533 | 58.5 · 1.533 / 58.5 · 1.533 | 52.7 · 1.433 / 52.9 · 1.467 | 45.5 · 1.767 | 45.5 · 1.767 |
    | 2HM 달리기 | 351 · 0.633 | 351 · 0.633 / 351 · 0.600 | 351 · 0.600 / 351 · 0.633 | 285.2 · 0.633 / 285.2 · 0.667 | 285.2 · 0.667 |

    보폭이 다른 파일은 포즈는 두고 시간 길이만 늘이거나 줄여, 정속 걷기·달리기에서 섞인 결과의 발 속도가 바닐라와 같아지게 맞춥니다. 모든 길이가 맞는 것은 아닙니다. 이동 거리 주석(`animmotion`)은 읽지 않습니다.
  - 옆 방향 걷기는 정속에서 옆 달리기 칸(`1HM_RunStrafeLeft/Right`, `2HM_RunStrafeLeft/Right`)과 40% 안팎 섞입니다. 이 칸도 같은 규칙으로 `H2H_RunStrafeLeft.hkx`·`2HW_RunStrafeRight.hkx` 같은 파일이 있으면 그 파일을 재생하므로, 옆 방향을 쓰는 모드는 이 파일도 넣는 것이 좋습니다(없으면 원래 무기의 팔 동작이 섞여 보입니다).
  - 맨손(`weapon="H2H"`)의 `use="own"`은 움직이는 동안 팔도 이동 애니메이션을 따르게 합니다. 바닐라의 맨손은 다리·몸통만 이동 애니메이션이고 팔은 고정 자세(`H2H_LocoMotionPose.hkx`)입니다. 서 있을 때의 맨손 자세, 질주, 1인칭, 막기 이동은 그대로입니다. `H2H_` 파일이 없는 방향은 한손 무기 애니메이션이 팔까지 재생되므로, 맨손 전용 트리를 쓰는 모드는 쓰는 방향의 파일을 모두 넣는 것이 좋습니다.
  - 막기 중 이동에도 같은 트리를 만들어, 그 무기가 원래 무기의 다리 대신 이 파일로 걷습니다(막기 이동은 하체만 쓰고 상체는 막기 자세입니다).
- 선언은 게임 전체에 **한 파일**만 씁니다: `SKSE\Plugins\AnimationInjector\Locomotion\Locomotion.xml`(대소문자 무관). 이 파일에는 `<Locomotion>`만 둡니다(동작·이벤트 등록과 함께 있으면 파일 전체를 건너뜁니다). 다른 XML에 있는 `<Locomotion>`은 읽지 않고 로그에 경고를 남깁니다.
- 두 모드가 넣으면 같은 경로의 파일이 겹치므로, 모드 관리자(MO2 등)의 우선순위가 높은 모드의 파일 하나가 통째로 쓰입니다. 전용 트리의 HKX도 같은 우선순위를 따릅니다. `AnimationSet`의 `id`에는 모드 이름을 적습니다(로그에 어느 모드의 파일인지 나옵니다).
- 바닐라와 비교: `AnimationInjector.ini`의 `[Debug] iLadderToggleKey`에 키를 지정하면 게임 안에서 켜고 끌 수 있습니다. 끄면 전용 트리(`<Tree use="own">`)가 바닐라 트리로 돌아가고 방향 유지도 꺼집니다. `<Walk>`·`<Run>`의 이동 속도는 이 키로 꺼지지 않습니다.

### 걷기·달리기 따로 재생 (`<Walk>`, `<Run>`, 1.2.0)

바닐라는 걸을 때 달리기를, 달릴 때 걷기를 조금 섞어 재생합니다. 두 애니메이션의 발 속도가 달라 섞인 만큼 발이 미끄러집니다. `<Walk>`와 `<Run>`은 이동 속도를 정하고, 그 속도에 맞춰 만든 파일을 섞지 않고 혼자 재생합니다. 둘 다 생략할 수 있고 하나만 써도 됩니다.

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="WalkAndRun">
  <Locomotion>
    <Walk speed="120" blend="0.3"/>
    <Run speed="320" blend="0.3"/>
  </Locomotion>
</AnimationSet>
```

- `speed`(필수, 1~1000): 플레이어와 NPC가 **모든 방향**으로 걷거나 달리는 속도(초당 게임 단위)입니다. 바닐라 걷기는 약 80, 달리기는 앞·옆 약 370, 뒤 약 200입니다.
  - 질주, 잠행, 수영, 승마, 활 조준, 공격 중 이동은 바닐라 속도 그대로입니다.
  - 막기 중에는 달리기 상태여도 `<Walk>`의 속도로 걷습니다. `<Walk>`가 없으면 바닐라 그대로입니다.
  - 이동 속도 효과와 장비 무게에 따른 감속(달리기)은 바닐라처럼 이 속도에 곱해집니다.
  - 속도는 `<Except>`로 뺀 무기 상태에도 적용됩니다.
- `blend`(0~2초, 기본 0.3): 그 걸음으로 바뀔 때 두 애니메이션이 섞이는 시간입니다. 달리다 걸으면 `<Walk>`의 값, 걷다 달리면 `<Run>`의 값을 씁니다. 하나만 선언하면 그 값을 양쪽에 씁니다.
- **주석**: 혼자 재생할 걷기 파일에는 `AI_WalkSplit`, 달리기 파일에는 `AI_RunSplit` 주석을 넣습니다(대소문자 무관, 시각은 어디든 됨). OAR로 교체한 파일도 파일 안의 주석으로 판단합니다.
  - 주석이 없는 파일은 바닐라처럼 섞입니다. 이동 속도는 이 파일에도 바뀌므로, 바닐라 속도로 만든 파일은 발이 전보다 더 미끄러질 수 있습니다.
  - 바닐라 속도로 만든 파일에 주석만 넣지 마세요. 디딘 발이 뒤로 가는 속도가 `speed`와 같아야 발이 땅에 붙습니다. 혼자 재생되므로 주기 길이는 자유입니다.
  - `RunStrafe` 파일에는 넣지 않습니다(혼자 재생하는 칸이 아닙니다).
- 이동 속도가 효과나 무게로 달라져도 애니메이션의 재생 빠르기는 바뀌지 않습니다.
- `<Except>`로 뺀 무기 상태에서는 주석이 있는 파일도 바닐라처럼 섞입니다.

### 출발 파일 (`<Start>`)

바닐라는 서 있다가 움직이면 서기 자세에서 걷기·달리기 순환 파일로 바로 섞입니다. 섞이는 동안 몸은 이미 움직이는데 발은 아직 걷지 않으므로 발이 밀립니다. `<Start>`는 순환 파일 앞에 방향별 출발 파일을 한 번 재생합니다. 플레이어와 NPC 모두에 적용됩니다.

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="MoveStart">
  <Locomotion>
    <Walk speed="120" blend="0.3"/>
    <Run speed="320" blend="0.3"/>
    <Start set="2HM" blend="0.1"/>
  </Locomotion>
</AnimationSet>
```

- `set`(필수): `1HM`·`2HM`·`2HW`·`H2H`·`Bow`·`CrossBow`·`Magic`. 세트마다 한 줄씩 씁니다. 무기를 꺼낸 이동에만 적용됩니다(무기를 넣은 이동과 은신은 바닐라 그대로).
- `blend`(0~2초, 기본 0.1): 서기 자세에서 출발 파일로 섞이는 시간입니다.
- `<Walk>`와 `<Run>`이 둘 다 있어야 합니다. `2HW`·`H2H`는 `<Tree … use="own"/>`이 있어야 하고, `<Except>`로 뺀 세트에는 쓸 수 없습니다.
- **파일**: 순환 파일 이름의 `Walk`·`Run` 뒤에 `Start`를 붙입니다. `Animations\2HM_WalkLeft.hkx` → `Animations\2HM_WalkStartLeft.hkx`, `Animations\2HM_RunLeft.hkx` → `Animations\2HM_RunStartLeft.hkx`. 걷기 8방향과 달리기 8방향, 세트마다 16개입니다. 마법은 `Mag_`, 석궁은 `DLC01\CrossBow_`로 시작합니다.
  - 16개가 모두 있어야 그 세트에 적용됩니다. 빠지면 로그에 경고를 한 번 남기고 그 세트는 출발 파일 없이 움직입니다.
  - 무브셋별 파일은 같은 이름으로 OAR에 넣어 교체합니다.
- **주석**: 출발 파일과 짝이 되는 순환 파일의 0초에 걷기는 `AI_WalkStart`, 달리기는 `AI_RunStart` 주석을 넣습니다. 이 주석이 없는 순환 파일은 출발 파일 없이 전처럼 재생되므로, 출발 파일이 없는 무브셋은 그대로 움직입니다.
- **출발 파일 만들기**
  1. 첫 프레임은 서기 자세, 마지막 프레임은 순환 파일의 첫 프레임과 같게 합니다.
  2. 걷기 8개는 서로 길이와 먼저 나가는 발을 같게 하고, 달리기 8개도 그렇게 합니다. 출발 도중 방향을 바꾸면 새 방향 파일이 같은 시각에서 이어지기 때문입니다.
  3. 캐릭터의 이동은 엔진이 정하므로 발을 그 거리에 맞춥니다.

     | 출발 뒤 | 0.1초 | 0.2초 | 0.3초 | 0.5초 |
     |---|---|---|---|---|
     | 걷기 120 | 8 | 20 | 32 | 56 |
     | 달리기 320(장비 무게로 실제 307일 때) | 8 | 28 | 58 | 119 |

  4. `FootLeft`·`FootRight` 주석은 순환 파일처럼 넣습니다.
- 이동하던 중에 공격·점프가 끝나 이동으로 돌아올 때는 출발 파일 없이 순환 파일이 이어집니다.
- 걷기와 달리기 사이의 속도(패드의 스틱, NPC)에서는 가까운 쪽 걸음의 출발 파일을 재생합니다.

### 반대 방향 전환

- `<Locomotion>`이 있으면 반대 방향으로 바꿀 때(앞↔뒤, 좌↔우) 이동 블렌드가 그 순간의 자세에서 0.2초 동안 교차합니다. 따로 쓸 것은 없습니다.
- **전환 동작**: 플레이어가 한 방향으로 달리다(달리기·전력질주, 잠행 아님) 반대쪽 키를 누르면 런타임이 이벤트를 보냅니다. 오른쪽→왼쪽은 `AI_Turn_RightToLeft`, 왼쪽→오른쪽은 `AI_Turn_LeftToRight`, 앞→뒤는 `AI_Turn_ForwardToBack`, 뒤→앞은 `AI_Turn_BackToForward`. 키를 누르는 순간(엔진이 감속을 시작하기 전)이라 HKX가 멈칫하는 브레이크부터 반대로 밀어내는 출발까지 맡습니다. 이 이벤트로 시작하는 동작은 `<Locomotion>`과 다른 XML에 둡니다.

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="PivotTurn">
  <Start event="AI_Turn_RightToLeft" to="PivotLeft"/>
  <Start event="AI_Turn_LeftToRight" to="PivotRight"/>
  <Action id="PivotLeft" clip="Animations\PivotTurn\PivotRightToLeft.hkx" enter="0.12">
    <Exit blend="0.2"/>
  </Action>
  <Action id="PivotRight" clip="Animations\PivotTurn\PivotLeftToRight.hkx" enter="0.12">
    <Exit blend="0.2"/>
  </Action>
</AnimationSet>
```

  - 속도: 앞·옆은 250 이상, 뒤로 달리기는 160 이상(뒤로 달리기 약 200, 뒤로 걷기 약 80). 걷는 중에는 보내지 않습니다.
  - 좌우는 옆으로 달릴 때만, 앞뒤는 키 방향대로 몸이 움직일 때만 보냅니다(뒤로 달리다 앞, 앞으로 달리다 뒤로 물러남). 캐릭터가 진행 방향을 보고 달리는 경우(True Directional Movement의 directional 설정 등)는 몸을 돌리는 것이라 보내지 않습니다.
  - 이전 키를 뗀 뒤 0.15초 안에 반대 키를 눌러야 합니다. 0.4초 안에는 다시 보내지 않습니다.
  - `enter`를 꼭 씁니다(0.1초 안팎). 달리던 자세에서 바로 들어가면 발 위치에 따라 한 프레임에 크게 튑니다(0.12초로 한 프레임 이동 68~135 → 16~21).
  - HKX: 반대쪽으로 달리던 자세에서 시작해 반대 방향 달리기 자세로 끝나게 만들고, 이동 거리(루트 이동)를 넣습니다. 이 동작이 끝나면 이동 애니메이션으로 `<Exit blend>` 동안 넘어갑니다.

## 검사하기

Animation Injector Editor 배포 파일에 든 `AnimationInjectorXmlCheck.exe`로 게임 밖에서 검사할 수 있습니다. 게임과 같은 규칙으로 읽습니다.

```
AnimationInjectorXmlCheck.exe "경로\MyMod.xml"
```

`Valid: …`가 나오면 게임이 읽을 수 있는 파일입니다. 오류가 있으면 어느 요소(예: `/AnimationSet/Action/MoveCancel`)의 무엇이 틀렸는지 나옵니다. 게임에서 읽히지 않은 파일은 `AnimationInjector.log`에 같은 이유가 남습니다.

동작 `id`는 파일(`AnimationSet id`)마다 따로라서, 여러 파일에 같은 `id`가 있어도 서로 덮어쓰지 않습니다. 두 파일이 같은 `AnimationSet id`를 쓰면 파일 경로 순으로 뒤 파일의 동작을 따로 다루고 로그에 경고합니다.
