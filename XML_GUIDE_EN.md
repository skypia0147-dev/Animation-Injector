# Writing Animation Injector XML

[한국어](XML_GUIDE.md)

Making action mods with Animation Injector Editor is recommended. This guide is for those who want to write the XML by hand. It covers what is used most. For anything not here, build it in the editor and look at how it is written with **XML preview (Ctrl+`)**. A hand-written XML also opens in the editor with its cards laid out automatically, so you can move over to the editor at any time.

Every example in this guide is a file Animation Injector reads as it is.

## Where files go

| What | Where |
|---|---|
| XML | `Data\SKSE\Plugins\AnimationInjector\<mod name>\<any name>.xml` |
| HKX | Under `Data\meshes\actors\character\`. `clip` is the path from that folder |
| Carry ragdoll values | `Ragdoll\<lift action id>.xml` next to the XML ([Carry ragdoll](#carry-ragdoll)) |

- Put the XML directly in the mod-name folder (folders below it are not read).
- Use only English letters, digits and common symbols in the file and folder names of HKX paths.
- Restart the game fully after changing an XML or HKX file.
- If a file has any error, the whole file is ignored. [Check](#checking-a-file) it before putting it in the game.

## The smallest file

Pressing G (RB on a pad) plays a roll HKX.

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="MyMod">
  <Start key="G" gamepad="RB" cooldown="0.5" to="Roll"/>
  <Action id="Roll" clip="Animations\MyMod\Roll.hkx">
    <Exit blend="0.2"/>
  </Action>
</AnimationSet>
```

- `<?xml … ?>`: the standard XML declaration (says the file is XML saved as UTF-8). It may be left out; if you keep it, it must be the very first line and the file must be saved as UTF-8.
- `<AnimationSet>`: the outside of the file. Keep `version="6"` as it is; give `id` a name of your own for each mod (English letters, digits, `_`).
- `<Start>`: how the action starts. `to` is the action to play. It does not start again until `cooldown` (seconds) has passed.
- `<Action>`: an action that plays one HKX. Its `id` must not repeat within the file; another mod may use the same `id` without the two mixing.
- `<Exit>`: the blend time (seconds) back to normal movement when it ends.

## Chaining actions

With a weapon drawn, G does slash 1; pressing G again during it leads on to slash 2.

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

| Element | Meaning |
|---|---|
| `<Transition to key from until>` | A key press between `from` and `until` moves on to the `to` action. `event="Name"` works in place of a key. A key transition can tell how its key is pressed with `press="tap\|double\|hold"` (Press kinds below, 1.0.8 or later) |
| `<Transition to on="end" blend>` | When this action ends (its Exit point) it moves on to `to` instead of ending. One per action, no key, `from` or `until`. Only in an action that ends at a time (not with `<Exit at="event:…">`) |
| `<Transition to on="release" from until>` | Charge end: moves on while the key is up inside the window. A state, not a moment: let go before the window opens, it moves on as it opens. `key`, `gamepad` or `control` name the key; without them, the key that started this action (a start's or a key transition's, kept through on="end" and on="release"). An NPC counts as releasing only at a loop's `maxHold` |
| `<Transition to on="move" from until buffer>` | Move transition: moves on when a movement key is pressed **in a charge** (while the key that started this action is down). With the charge key up a movement key does nothing and a buffered one is dropped (`on="release"` goes then). An action on a tapped key, such as a dodge, chains by a key transition on its key with a direction card (`<Transition condition="…" key=…>`). As a key transition: a press inside the window goes at once, one made before it opens is buffered and goes as it opens (`buffer="false"`: no buffer). A movement key held as the window opens counts as buffered too — held, the action plays once after another; let go, the one playing plays to its end. The card picks by the direction held (or the one pressed if it is already up), read as a movement condition reads it, TDM included. No key or event, the player only. Into the same action it plays that action again from the start; a loop choosing itself plays on (a charge keeps going). For directional dashes picked by a `movementDirection` card |
| `<Transition to on="npc" from until>` | A transition an NPC chooses itself (1.1.0). Once each time the window opens, an NPC in combat reads its checks with its combat target as the partner and moves on when they hold. Several `on="npc"` transitions opening together are tried in file order and the first that holds goes. Never the player's. No key, event or `buffer`; full-body actions only ([NPC attack chains](#npc-attack-chains)) |
| `<Transition … from="…" bufferFrom="seconds">` | A key pressed or an event received before the window opens (buffered) counts only from this clip time (seconds) on (1.1.0); an earlier one is dropped. Example: held in a light attack's window, the engine sends a power event 0.25 s later; with `bufferFrom="0.35"` on the next hit's power transition that event is dropped, while a power key pressed after it goes as the power window opens. Only on a key, event or move transition whose buffered window (`buffer` not false) opens later (`from`) |
| `<Transition … cooldown="seconds">` | After this actor took this transition it does not take it again for that long (game seconds, 0~600; 1.1.0). Any transition but an ending one |
| `<Transition end="true" …>` | Ending transition (1.0.8 or later): instead of going to another action it ends this one at once (leaving with `<Exit blend>`). Its trigger is any other transition's: a key (`key`, `gamepad`, `control`, `input`, `press`), an `event`, `on="release"`, `on="move"`, with a window (`from`, `until`, `buffer`). No `to`, condition card, `blend`, `partnerTo` or `on="end"`. Ordinary actions only. Example, a loop started by an event and ended by another: `<Action id="Loop" clip="…" loop="true" maxHold="600"><Transition end="true" event="StopLoop"/></Action>` |
| `<MoveCancel at blend>` | After `at`, a movement key cancels the action back to walking or running. An NPC in combat gets movement back from `at` and leaves as soon as its AI moves or attacks (or plays on if it stays) |
| `<IFrame from until>` | Invulnerable in that window |
| `<HyperArmor from until>` | Stagger resistance in that window |
| `<TimeScale factor from until ease>` | The whole world's time scale in that window (only when the player plays it). `factor` 0.05~5 (0.5 is half speed); `ease` is the real seconds it takes to reach the factor, and back to normal speed at the window's end (0~2; left out, at once). Normal speed also comes back when the action is cut short |
| `<Rotate from until>` | Can turn in that window. True Directional Movement takes no movement input during an action, so while a movement key is held there the runtime turns the player as TDM's setting would (vanilla style: the camera's front; directional: the keys' way from the camera) |
| `<Cost stamina magicka health measure at>` | Resource cost: stamina, magicka, health (health never its last point). `measure="percent"`: percent of each maximum (0~100); without it, the values as written |
| `<Exit at blend>` | When it ends and how many seconds it blends. Without `at`, the blend starts `blend` seconds before the clip's end and is complete at the end (the clip left plays on to its end while it blends into the next, 1.2.0). With an `on="end"` transition it is that transition's blend before the end (or the destination's `enter` when it has none). Without `blend` (the graph's own effect), 0.05 seconds before the end. With `at`, the blend starts at that time, and whatever of it outlasts the clip blends from the clip's last pose |

`<Action>` attributes: `enter` (blend seconds going in), `attack="attackStart"` (attack data: the race's attack data of that name is the character's attack data while the action plays; the engine reads the damage multiplier, stagger and whether it is a power attack from it, and Precision its collision. See Attacks and power attacks below), `air="both"` (ground and air) / `"only"` (air only; without it, ground only), `view="first"` or `"both"` (a first-person action; first-person HKX files go at the same path under `_1stPerson`), `otherView="switch"` (the view switch, 1.0.8 or later: a third-person action started in first person, or a first-person action started in third person, switches the camera to the action's view, plays, and returns to the view it started from when it ends. Without it the action does not start in the other view. Not with `view="both"`, nor on a first-person pair. The `firstPerson` of 1.0.7 and earlier is not read), `loop="true" maxHold="3"` (a loop: the clip plays over and over, and after `maxHold` seconds (default 3) the key counts as released, counted from the press of the key that started the charge while it is still down, so directional loops share one clock; without an on="release" transition it ends then. Ordinary actions only; no `<Exit at>` or on="end" transition. Feature times (i-frames, rotation…) count from the action's start and take no `end-…`; transition windows (`from`, `until`) open and close again **every cycle**, `until="end"` and `end-…` meaning that cycle's end; HKX annotation events come again every cycle), `optional="true"` (an optional clip, 1.1.0: a clip a moveset may or may not have. When this HKX is neither at its own path (loose or in a BSA) nor, by the same name, in any OAR or DAR folder, the runtime does not make the action or register its animation name; a condition row going to it counts as false and the next row is read, and an on="end" transition to it counts as none, so the action ends as it would. A character's ordinary full-body actions only (no `<Pair>`, `body` or creature `rig`). For example MCO's charge and transition clips. A clip installed anywhere makes the action; for an actor OAR has no file to give (a weapon whose moveset lacks it) it ends as its clip activates: a loop counts as let go, an action with an on="end" goes there, any other exits), `speed="weaponSpeedMult"` (playback speed, 1.1.7: the clip plays at the value of that graph float variable, following it as it changes. `weaponSpeedMult` follows the weapon's speed, perks and spells as vanilla attacks do. A variable the graph lacks is added by the runtime, starting at `speedStart`, else 1. Every time in the action (feature windows, transition windows, `<Do at>`) counts clip time: at speed 0.5, `from="1"` is 2 real seconds in. A character's ordinary full-body actions only (no `<Pair>`, `body` or creature `rig`)), `speedStart="1"` (with `speed`: the variable is set to this value each time the action starts. When the clip's HKX annotations change it (`PIE.@SGVF|MCO_AttackSpeed|1.2`), the clip follows them. For example MCO's ADXP: `speed="MCO_AttackSpeed" speedStart="1"`), `aimPitch="30"` (aim up and down, 1.2.0: while it plays the upper body leans back as the player looks up and bends forward as it looks down, so an attack reaches the height looked at. It turns by the look's own angle up to this many degrees, 1 to 60, and the legs and the movement stay the clip's. With a target lock it follows the target's height. Only the player in third person, an NPC keeps the clip's pose. `[Input] bAimPitch = false` in `AnimationInjector.ini` turns it off for every action. A character's ordinary full-body actions only (no `<Pair>`, `body`, creature `rig` or `view="first"`)), `guard="true"` (a block reaction, 1.2.4: started while the actor is blocking, the block stays up while the action plays and carries on into the block after it. It drops the moment the actor stops blocking (the player lets go of the key, an NPC lowers its guard) or a stagger, a dodge, a jump, a ragdoll or another action takes over, and does not come back within the action. A following block reaction with `guard="true"` takes it over. An action started without a block is left alone. A character's ordinary full-body actions only (no `<Pair>`, `body` or creature `rig`)).

**Vanilla clips** (1.1.7): when `clip` is a vanilla HKX path the character's graph already plays (e.g. `Animations\1HM_AttackPowerBwd.hkx`, `Animations\1HM_RecoilLeft.hkx`), the action plays it as the vanilla clip does. A vanilla HKX carries no annotations: its events (`HitFrame`, `weaponSwing`, footsteps…) are on the behavior's clip and its movement is in the animation data, so the runtime gives both to the action's clip. Nothing needs to be written. When several vanilla clips use the file, the first found is followed; in first person only the events are given.

**Chaining and annotations** (1.1.7): while one action blends into another, the HKX annotations of the clip being left do not reach the new action (the previous clip's next-hit window does not open again in the new one). A transition back into the same action still gets both, as before.

**Charge example**: `<Start control="rightAttack" press="hold" to="ChargeStart"/>` → ChargeStart's `<Transition to="ChargeLoop" on="end"/>` and `<Transition condition="ChargeLevel" on="release" from="0.2"/>` → `<Action id="ChargeLoop" loop="true" maxHold="3">` with `<Transition condition="ChargeLevel" on="release"/>` → the ChargeLevel card picks the strong or weak release by `<Check kind="heldTime" compare="ge" value="1.5"/>`.

**Ended by a dodge or a stagger** (1.1.9):

- Another mod's dodge ends any full-body action. Whenever the dodge comes, the action ends within 0.1 s and the dodge plays. Nothing is declared for it: the events dodge mods add to the graph (1hm_behavior) are found as it loads (log `[ActionYield]`). An action whose own `<Transition event="…">` waits for that event takes it first.
- A stagger ends any full-body action. To play through it, use `<HyperArmor>` (stagger resistance) or `<IFrame>` (invulnerable). Neither keeps a dodge out.
- A `<Pair>` is not ended (the engine holds it).
- Give `signal="Staggered"` to an action that is a stagger. No dodge ends it, as with a vanilla stagger, and the condition `actorStatus="staggered"` holds, so another set can keep its attacks from starting during it. The engine's stagger flag ends with the action (1.2.2).
- An action playing in first person is not ended by a dodge (the dodge mods' events are in the third-person graph). A stagger ends it.
- With `[Input] bBlockCancel = true` in `AnimationInjector.ini` (off by default), the player's block also ends an attack (an `attack=` action, or one between two attacks) at any time and the block plays. A block pressed within 0.2 s of the attack key does not, and has to be pressed again. Bows and crossbows, NPCs and actions that are not attacks are left out.

**Attacks and power attacks** (measured with 1.0.9):

- A power attack action names power attack data in `attack`: `attackPowerStartInPlace` (standing), `attackPowerStartForward`, `attackPowerStartBackward`, `attackPowerStartLeft`, `attackPowerStartRight`, `attackPowerStartSprint` (sprinting) and so on. Its damage then takes the race data's multiplier (2x by default) and the hit counts as a power attack (`IsPowerAttacking`), as in vanilla.
- The engine takes the stamina: at each hit (the HKX's `HitFrame` annotation) the same amount as a vanilla power attack goes; a multi-hit power attack with two `HitFrame`s takes it twice (as it does played by the vanilla behavior). So **a power attack action takes no stamina `<Cost>` (or `cost` function)**: with one, both are taken. Light attack data (`attackStart`) costs no stamina from the engine; a light attack that should cost some takes a `<Cost>`.
- The runtime does not keep a power attack from starting without stamina, as vanilla does. To keep it, put a condition in the start or transition that goes to it: `<Transition to="Power" control="rightAttack" press="hold"><Check kind="resource" option="stamina" measure="current" compare="gt" value="0"/></Transition>`.
- A transition on the attack key keeps the presses made during the action (buffered ones included) from the game, so a buffered press costs nothing; the stamina goes when the action starts and hits.
- Power attack perks look at the kind of attack data. For example Savage Strike (one-handed) and Devastating Blow (two-handed) apply to standing power attacks (`attackPowerStartInPlace`) only, Critical Charge to sprinting power attacks (`attackPowerStartSprint`) only. For the perks a vanilla attack gets, pick the data of the direction it is.
- The clip needs `HitFrame` annotations for the engine to hit (and take the power attack's stamina); `weaponSwing` serves the swing sound and the like.

**Writing times**: `0.4` (seconds from the clip's start), `end` (the clip's end), `end-0.1` (0.1 seconds before the end), `event:Name` (the moment that HKX annotation event comes).

A `<Transition>`'s `from` can be end-based too (1.1.8). Its `until` is then a later end-based time or left out (the clip's end). Example: MCO's charge attack is `<Transition to="PowerLoop1" event="MCO_ChargedAttack" from="end-0.12"/>`. Only a power attack whose clip has the `MCO_ChargedAttack` annotation goes into the loop 0.12 seconds before its end, and one without it simply ends (an event that comes before the window is remembered as a buffered input). The window may open later than the action's end point (`<Exit>`, by default its `blend` before the clip's end): once the event or key has come and the checks hold, the action plays on to the window and goes from there. If the checks stop holding on the way, it ends then (1.2.6).

## Choosing by conditions

The sprint key does a different dodge for each movement direction, only with a weapon drawn and at least 10 stamina.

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

How conditions inside a `<Start>` are read:

1. The `<Check>` elements at the top are common conditions. All must hold before going on.
2. `<Row to="action">` rows are tried from the top; the first row whose conditions all hold plays its action. With `match="any"`, one is enough.
3. `<False>` is for when nothing holds. Left empty, it does nothing; `<False to="action"/>` plays another action.
4. With common conditions only and no rows, write `<True to="action"/>`.

- Add `not="true"` to turn a condition around. Group conditions of which one is enough in `<Or>…</Or>`.
- To use the same conditions in several places, write them once at the root as `<Condition id="Name">` and point to them with `condition="Name"`.
- `<Transition>` and QTE results take conditions the same way.

Common conditions:

| `kind` | Also takes | Holds when |
|---|---|---|
| `actorStatus` | `option="weaponDrawn\|combat\|sneaking\|blocking\|sprinting\|swimming\|mounted\|staggered\|ragdoll\|recovering\|bleedingOut\|killmove\|paired\|attacking"` (several, comma separated: any of them) | in that state. `staggered` is a vanilla stagger or an action with `signal="Staggered"` (1.1.9). `attacking` is any attack stage (a swing, a bow draw, a bash and so on) or the graph's `IsAttacking` (attacks a behavior mod plays, such as BFCO), or an attack action (`attack=`) or an action between two attacks of any set playing (1.2.0) |
| `air` | `option="any\|falling\|rising"`; `falling` and `rising` also take `compare` `value` (the height fallen) | in the air (at all / falling / rising) |
| `protection` | `option="essential\|protected"` | essential or protected |
| `female` `interior` `child` | nothing | when so |
| `actorType` | `option="player\|npc\|animal\|creature\|undead\|daedra\|dwarven\|dragon"` | the actor is the player, an NPC or of that kind. For an event start the player alone uses, a common condition `<Check kind="actorType" option="player"/>` |
| `resource` | `option="health\|stamina\|magicka"` `measure="current\|percent"` `compare` `value` | the value compares so |
| `equippedType` | `hand="left\|right"` `type` | that kind in that hand: `sword` `dagger` `axe` `mace` `greatsword` `battleaxe` `warhammer` `bow` `crossbow` `staff` `shield` `spell` `torch` `unarmed` |
| `attackState` | `state` | the attack stage: `none` `draw` `swing` `hit` `bowDraw` `bowDrawn` `bowReleased` and more |
| `movementDirection` | `option="forward\|back\|left\|right\|none"` | the movement key direction. In True Directional Movement's directional mode the character turns toward the input and runs forward, so any held movement key reads `forward` (without TDM or in its other modes, the keys as pressed) |
| `chance` | `value` (0~100) | with that chance |
| `magicEffect` `perk` `spell` `race` `faction` `keyword` | `plugin="Mod.esp"` `form="hex ID"` | it has that. When the plugin is not installed or has no such form, nothing has it and the check is false (1.2.1; true with `not="true"`) |
| `keyword` `wornKeyword` `equippedKeyword` | `keyword="WeapTypeClaw"` (editor ID) instead of `plugin` `form`. `equippedKeyword` takes `option="left\|right\|either"` | it has that keyword (itself, the gear it wears, the gear in that hand). Names match without case; when two plugins use one name, the later loaded wins. A name no loaded plugin has is carried by nothing, so the check is false (1.1.0; one info line in the log). A row naming another mod's keyword therefore just does not match for players without that mod |
| `global` | `plugin` `form` `equals` | the global equals the value; false when there is no such global (1.2.1) |
| `previousAction` | `actions="A,B"` (this file's actions) `within="seconds"` | it did that action just before |
| `weather` | `option="pleasant\|cloudy\|rainy\|snow"` | that weather |
| `hitReceived` | `option="normal\|power\|bash\|sneak\|blocked"` `within="seconds"` | the last weapon hit it took was normal (no power attack, no bash), a power attack, a bash, a sneak attack or blocked. Spells do not count. On a block, use it in `<Start event="blockHitStart">` with `within="0.5"` |
| `recentEvent` | `events="event,event"` `within="seconds"` | one of those animation events reached it within that time (events sent to the graph and events the graph sends). To skip the `sprintStop` right after a sprint attack: `<Check kind="recentEvent" events="attackStop" within="0.5" not="true"/>` |
| `foot` | `option="left\|right"` | the foot that last touched the ground is the left or the right one (of the locomotion's `FootLeft` and `FootRight`, the one that came last, at any speed). A stop for each foot: `<Start event="moveStop"><Check kind="actorType" option="player"/><Row to="StopLeft"><Check kind="foot" option="left"/></Row><False to="StopRight"/></Start>` |
| `gameHour` | `compare` `value` | the game hour compares so |
| `heldTime` | `compare` `value` | how long the key that started this action was held, in seconds; when an on="release" transition chooses, from the press to the release. The player only (unknown for an NPC) |
| `held` | `control` | whether the key bound to that game control (`rightAttack` and so on, the names of a transition's `control`) is held now (1.1.8). It follows the player's rebinding and the gamepad. False for anyone but the player. Example: MCO's charge goes into its loop only while the attack is still held, `<Row to="PowerLoop1"><Check kind="held" control="rightAttack"/></Row>`. A press another mod keeps from the game (For Honor Power Attack's right click) counts as held too (1.2.6). |
| `space` | `distance` `direction="selfForward\|selfBack\|selfLeft\|selfRight"` | there is that much open space that way |
| `distance` | `compare` `value`; `measure="reach"` (1.1.0) | The distance to the partner. With `measure="reach"` it is the gap past the weapon's reach (distance − this actor's attack reach − the partner's radius): 0 puts the partner at the weapon's tip, below 0 is already within reach. One number fits a dagger and a greatsword. Only where there is a partner (pairs, combat-target starts, `on="npc"` transitions, combat starts) |
| `graphVariable` | `variable="name"` `type="bool\|int\|float"` `compare` `value` | Compares a graph variable of the actor (1.1.0; a bool reads 0 or 1). The runtime adds every variable a check names to the third-person character graphs, so an HKX annotation (Payload Interpreter's `@SGVI\|name\|value` and the like) can set it without a behavior patch. A variable the graph already has (from that behavior mod) is used as it is. `compare="exists"` (no value) asks whether the graph has the variable at all instead of its value; the variable of such a check is not added to the graph, so it tells whether a behavior patch is installed (a sub-behavior's variables are found too). For example, NBTP - MCO does not start with MCO's Nemesis patch installed: `<Check kind="graphVariable" variable="MCO_BlendLength" type="float" compare="exists" not="true"/>`. A variable another file compares by value is added by the runtime and then always exists |

`compare` is `lt` (less) `le` (less or equal) `eq` (equal) `ge` (greater or equal) `gt` (greater) `range` (between `value` and `upper`).

## Running features on events

When an annotation event placed in the HKX comes, a feature runs. Register the event and its feature once in `<EventRegistry>`; numbers such as strength go in each action's `<EventValues>`. To run one at a set clip time, write `<Do at="seconds">`.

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

A feature applies to the actor that sent the event (the one playing the action).

Numbers written on a registered `<Do>` itself are used when the sending action gives no `<EventValues>` for it (1.1.0). This is how an event from a clip another mod's action plays (one swapped in by OAR, say) gets its numbers. An action's `<EventValues>` replace the registry's numbers entirely. A shake's or a strike's `duration` is not written in the registry.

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

| `op` | Does | Main values |
|---|---|---|
| `hide` / `show` | Hide weapon and shield / show them again | |
| `magic` | Magic effect: `action="cast"` casts it once at the actor, `action="add"` keeps it on (a spell that is not an ability or a disease is cast instead), `action="remove"` takes it off (one the actor had too) | `action` `plugin` `form` |
| `iframeOn` / `iframeOff` | Invulnerability on / off | |
| `armorOn` / `armorOff` | Stagger resistance on / off | |
| `rotateOn` / `rotateOff` | Allow turning / stop it | |
| `cost` | Resource cost (health never its last point) | `stamina` `magicka` `health`; the registry's `measure="percent"`: percent of the maximum |
| `shake` | Camera shake (player) | `strength` `duration` |
| `timeOn` / `timeOff` | Change the time scale / set it back (player). Not a clip-time feature of an ordinary action: use `<TimeScale>` | `factor` (0.05~5; 0.5 is half speed), `ease` (real seconds to reach it and to set it back, 0~2) |
| `stopVelocity` | Stop sliding momentum | |
| `strike` | Hit with weapon damage | target `pick="combatTarget\|partner\|crosshair\|area"`, reaction `reaction="none\|stagger\|push"`; values `ratio` (weapon damage multiplier) or `amount` (fixed damage), `strength` (stagger), `force` (push) |
| `ragdoll` | Knock into ragdoll | `direction="down\|up\|forward\|backward\|left\|right"`; value `force` (0~20) |
| `fireArrow` | Shoot the equipped arrow at the crosshair (player) | value `damage` (% of a full draw's damage) |
| `sound` | Play a sound | `file="sound\…\a.wav"` or `plugin` `form`; value `volume` (0~1) |
| `globalSet` | Change a global's value | `plugin` `form` `restore="end"` (set back when it ends); value `value` |
| `modEvent` | Send a mod event to Papyrus | `name` `text`; value `number` |
| `animEvent` | Hand an animation event to the actor as if its graph had sent it (1.1.0). Whatever the engine does on that name happens: `AttackWinStart`/`AttackWinEnd` open and close the window in which a vanilla NPC picks its next attack ([NPC attack chains](#npc-attack-chains)) | `name` |
| `cancel` | End the pair | |
| `gripHold` | Grip hold: keep the hand's weapon bone (right: Weapon, left: Shield) at its value at this moment, past the end of the action ([Grip hold](#grip-hold)) | `hand="right\|left\|both"`, `view="third\|first\|both"` (default third) |
| `gripRelease` | End a grip hold (at once) | `hand`, `view` |
| `attackDataOn` | Change the attack data (1.1.0): the actor's attack data becomes its race's attack data of that name, over the action's `attack=` ([Attack data by event](#attack-data-by-event)) | `name` (the attack data's event name: `attackStart`, `attackStartLeftHand`, `bashStart` …), `duration` (seconds, then it ends) |
| `attackDataOff` | End the changed attack data: back to the action's `attack=` (or the value from before) | |
| `graphSet` | Write a graph variable (1.2.0): a variable registered in `<VariableRegistry>`, as the type it is registered with (a bool is true when not 0, int, float). It stays in the graph until written again and is kept in the save. Use it for a mod's own state that an OAR condition (`CompareValues` on a graph variable) reads, with no esp or spell. The value is the registry's and an action's `<EventValues>` does not change it | `name`, `value` |

A feature that stays on (hiding, invulnerability and such) ends when its pair (`show`, `iframeOff`, ...) comes or when the actions that follow have all ended. But `iframeOn`, `armorOn`, `rotateOn` and `timeOn` turned on by a registered event, while some event is registered with their pair, stay on until that event comes, even after the animation ends (they end on death, ragdoll or a load). But when the HKX that sent the on event also sends the off event later, it works as a range: it ends when the off event comes or when that HKX ends or is cut short. This holds for our actions and for any other mod's or vanilla HKX alike. A registered on function with a `duration` (seconds, 0~60) ends when that time is up; an off event before then ends it then, and it lasts its time even when the HKX ends or is cut short (real seconds for a time scale, game time for the others).

A feature run by an event can be held back with a `delay` (seconds) value (not firing an arrow). In a pair's `<Do at>`, `target="initiator|receiver|both|player"` says whom it applies to.

## Registering graph variables (VariableRegistry)

1.1.0. The runtime puts every graph variable written in `<VariableRegistry>` into the third-person character graphs (the player's and NPCs'). Open Animation Replacer (OAR) conditions, HKX annotations and other SKSE plugins read and write it by name, with no behavior patch and no other variable registration plugin.

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="MyMoveset">
  <VariableRegistry>
    <Variable name="iMyMoveset_MoveInput" type="int" source="moveInput"/>
    <Variable name="iMyMoveset_Stance" type="int"/>
  </VariableRegistry>
</AnimationSet>
```

- `name`: 1–64 letters, digits or `_`. Every mod shares the names, so put your mod's name first. `type`: `bool` `int` `float`. The initial value is 0 (false).
- Without `source` only the name is registered. Something else writes the value (another plugin's `SetGraphVariableInt`, a Payload Interpreter annotation).
- With `source="moveInput"` (`type="int"`) the runtime keeps the variable at **the player's movement input direction**: 0 none, 1 forward, 2 right, 3 back, 4 left. It reads the keyboard and the gamepad's left stick, and a diagonal counts as its larger side. It is the input as pressed, even when True Directional Movement turns the character. It is written only when the value changes. NPCs have no input: theirs stays 0.
- `source="strafeInput"` (`type="int"`) is the same value, but 0 while the movement keys **turn** the character instead of moving it sideways or back (True Directional Movement's directional setting, without a target lock). Use it for conditions that should pick only when the character strafes, such as a moveset's left, right and back attacks. An OAR condition on TDM's own global (`TDM_DirectionalMovement`) is wrong inside an action (a combo): TDM receives no movement input there and reports directional whatever the setting.
- With `source="foot"` (`type="int"`, 1.2.0) the runtime keeps the variable at **the foot that last touched the ground**: 1 the left (`FootLeft`), 2 the right (`FootRight`), 0 after a load until the first step. For the player and NPCs alike, from the foot events of the walk and run clips. Use it to pick a stop idle by the foot in OAR (no action plays, so drawing, sheathing and blocking work as they do).
- A variable of that name already in the graph (made by a behavior mod) is used as it is. One of another type is not added and is logged.
- A file may hold only `<VariableRegistry>`. Up to 256 per file.

An OAR condition reads it like this (an attack made while holding the forward movement key):

```json
{
  "condition": "CompareValues",
  "Value A": { "graphVariable": "iMyMoveset_MoveInput", "graphVariableType": "Int" },
  "Comparison": "==",
  "Value B": { "value": 1.0 }
}
```

## HKX annotation commands (`AI.`)

An HKX annotation `AI.Command|value|value` runs a feature at its time with no registration. The values are the ones written in the annotation, so it works the same in any other mod's or vanilla HKX. The command name ignores case, and every value must be written. The feature applies to the actor that sent the annotation.

| Command | What it does |
|---|---|
| `AI.IFrameOn[\|span]` / `AI.IFrameOff` | Invulnerability on / off |
| `AI.ArmorOn[\|span]` / `AI.ArmorOff` | Stagger resistance on / off |
| `AI.RotateOn[\|span]` / `AI.RotateOff` | Allow turning on / off |
| `AI.TimeOn\|factor\|ease[\|span]` / `AI.TimeOff` | Time scale (player). Factor 0.05~5, ease 0~2 real seconds |
| `AI.Hide` / `AI.Show` | Hide / show the weapons |
| `AI.MagicAdd\|plugin\|form` · `AI.MagicRemove\|…` · `AI.MagicCast\|…` | Add · remove · cast a magic effect |
| `AI.Cost\|stamina\|magicka\|health` · `AI.CostPercent\|…` | Spend resources (amounts / percent of each maximum) |
| `AI.CamShake\|strength\|duration` | Shake the camera (player) |
| `AI.StopVelocity` | Stop the sliding speed |
| `AI.Ragdoll\|direction\|force` | Ragdoll (direction down·up·forward·backward·left·right, force 0~20) |
| `AI.FireArrow\|damage` | Fire an arrow (percent of a full draw's damage, player) |
| `AI.Sound\|file\|bone\|volume` · `AI.SoundForm\|plugin\|form\|bone\|volume` | Play a sound (bone spine·head·rightHand·leftHand·root) |
| `AI.GlobalSet\|plugin\|form\|value` | Change a global's value (not set back) |
| `AI.ModEvent\|name\|text\|number` | Send a mod event to Papyrus |
| `AI.CancelPair` | End the pair |
| `AI.GripHold\|hand\|view` | Grip hold (hand right, left, both; view third, first, both) |
| `AI.GripRelease\|hand\|view` | End a grip hold |
| `AI.AttackDataOn\|name` | Change the attack data (add `\|seconds` after the name to end it after that time) |
| `AI.AttackDataOff` | End the changed attack data |
| `AI.SheathSyncOn\|scabbard bone\|holding node\|blend` / `AI.SheathSyncOff\|blend` | Scabbard sync on / off (1.2.4, below) |

**Scabbard sync**: while a clip draws or sheathes a weapon, the scabbard keeps the distance and angle to the weapon that the HKX was made with, whatever the character's body and skeleton. The scabbard follows the right hand's weapon. Example: `AI.SheathSyncOn|WeaponBack|WeaponBackDefault|0.15` … `AI.SheathSyncOff|0.25`

- Scabbard bone: `WeaponBack` (greatsword, battleaxe) · `WeaponSword` · `WeaponDagger` · `WeaponAxe` · `WeaponMace`.
- Holding node: the scabbard moves only while the user's hangs at this node. It is the XPMSSE node's name without `MOV ` (`WeaponBackDefault`, `WeaponBackSWP`, `WeaponSwordDefault` and so on), so a user who chose another style keeps their scabbard where it is. Empty (`AI.SheathSyncOn|WeaponBack||0.15`) means wherever it hangs. A skeleton without `MOV ` nodes counts as `<scabbard bone>Default`.
- Blend: 0 to 5 seconds, the time taken between the scabbard's own place and the synced one.
- Times are read from the clip, not from events. Turn it on only while the weapon is in the hand: for a draw from the start (0 s) until the tip has left the scabbard, for a sheathe from the start until just before `weaponSheathe`. Without an off annotation it lasts to the end of the clip.
- While a blend with another animation holds the hand away from this clip's pose, the scabbard does not follow. Only place and angle are matched, not size. No XML is needed.

A strike has no command for its many settings; register it on an event. An on command ends by the rules above; an off command can always be sent, so without one it stays on until death, ragdoll or a load. Commands and registered events are one feature (`AI.IFrameOff` also ends invulnerability a registered event turned on).

## Payload Interpreter annotations (`PIE.`)

1.1.0. Clips made for MCO and its movesets carry annotations for Payload Interpreter. When Payload Interpreter is not installed the runtime runs three of them itself, so a moveset that uses only these plays without Payload Interpreter.

| Annotation | What it does |
|---|---|
| `PIE.@SGVI\|variable\|value` | Sets a graph int variable of that actor (e.g. `MCO_nextattack`) |
| `PIE.@SGVF\|variable\|value` | Sets a graph float variable (e.g. `MCO_AttackSpeed`) |
| `PIE.@CAMSHAKE\|strength\|seconds` | Shakes the camera |

- With Payload Interpreter installed the runtime does not touch `PIE` annotations. A command runs once.
- A variable must be in the graph to be written. The runtime puts in the ones a check (`graphVariable`) reads or a file registers in `<VariableRegistry>`.
- Payload Interpreter's other commands (`@CAST` and the rest) and a mod's own macros (`PIE.$Name`) are not handled. A mod whose clips use them needs Payload Interpreter or its own plugin.
- The runtime registers the event name `PIE` in every graph.

## Grip hold

For an action that changes how the weapon is held, such as switching to a reverse grip, and the grip should stay after the action ends (1.0.9 and later). H switches to a reverse grip and keeps it; J goes back to the normal grip.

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

- `gripHold` remembers the weapon bone's position and rotation relative to the hand at that moment (right hand `Weapon`, left hand `Shield`) and keeps that value in every animation that plays afterwards, attacks and part actions included. The body and arms move as the animations say; only the way the weapon is held stays.
- `gripRelease` lets go at once: from that frame the animation's value shows. Start the release action's first frame in the reverse grip and no seam shows.
- Released on its own when: the weapon is sheathed, that hand's equipment changes, death, ragdoll, loading a save.
- `view`: the views it holds in (`third`, `first`, `both`). The value taken in the view the action played in is carried over to the other view, so the hold works in first person even when the action has no first-person HKX.
- The left hand needs Left Hand Equipment Overhaul 2.0 or later: vanilla's adjustment (`DW_ShieldAdjustment`) overrides the Shield bone. Make left-hand reverse-grip HKX from the reference pose, with an `Adjustment_Additive` annotation at 0 seconds, and an `Adjustment_Off` annotation at the end of the release action. For a left-hand hold carried over to the other view, Animation Injector sends that view `Adjustment_Additive` itself, and `Adjustment_Off` when the hold ends.
- Also usable as a registered event: `<Event name="…"><Do op="gripHold" hand="right" view="both"/></Event>`. Any HKX that sends that event name runs it, ours or another mod's, vanilla or OAR. The HKX annotation commands are `AI.GripHold|right|third` and `AI.GripRelease|right|third`.

## Attack data by event

1.1.0. Attack data is what the engine reads as "what attack is this": the damage multiplier, the stagger, whether it is a power attack, which hand's weapon strikes and the perks that apply. There are three ways to set it.

| When | Way |
|---|---|
| One action, one attack data | the action's `attack=` |
| The hand changes within a clip, or OAR swaps the clip per moveset and the value has to differ | the HKX annotation `AI.AttackDataOn` |
| Several clips use the same value, kept in one place in the XML | the registered event `attackDataOn` |

The name is the event name of one of the race's attack data (`attackStart`, `attackStartLeftHand`, `attackPowerStartInPlace`, `bashStart` …, see "Which name to pick" below). A name the race does not have changes nothing, and the log lists the names it has.

**The action's `attack=`** (`<Action id="Power1" clip="…" attack="attackPowerStartInPlace">`)

- Put in as the action starts playing; the value from before comes back as it ends.
- In a combo the next action's value takes over. An earlier action ending late leaves the next one's value alone.
- If the engine starts a vanilla attack during the action and changes the value, it is the engine's from then on, and the action's end does not put anything back.
- When the action kept an attack event from the vanilla graph (a transition took an attack key pressed during it, say), that vanilla attack never plays: the value the engine wrote for the event is replaced by the action's on the next update, before the hit.

**The HKX annotation** `AI.AttackDataOn|name`, `AI.AttackDataOn|name|seconds`, `AI.AttackDataOff`

```
0.10  AI.AttackDataOn|attackStartLeftHand|0.4
0.35  HitFrame
```

- `|seconds` is how long the value holds from the annotation. The example uses the left-hand data from 0.10 to 0.50 s of the clip and ends by itself at 0.50 s, with no off annotation. It counts game time: it does not run down while the game is paused, and runs slower in slow motion. Without it there is no time limit; with it, any of the ends below that comes first still ends it (it is "at most this long").
- Put `AI.AttackDataOn` before the `HitFrame` and `AI.AttackDataOff` after it: the engine and Precision read the value at the hit.
- It is over the action's `attack=`, and each one in a clip changes it again. For a right, left, right three-hit clip, put `AI.AttackDataOn|attackStartLeftHand|0.3` before the second hit; if the action's `attack=` is a right-hand value, it is back by the third hit.
- It ends at whichever comes first: `AI.AttackDataOff`, the end of the clip that sent it, played through or cut short (no off annotation needed), its `|seconds` running out, or the engine starting a vanilla attack and changing the value. Then the action's `attack=` is back, or the value from before once the action has ended too.

**The registered event** `<Do op="attackDataOn" name="name" duration="seconds"/>`, `<Do op="attackDataOff"/>`

```
<Event name="MyLeftSwing"><Do op="attackDataOn" name="attackStartLeftHand" duration="0.4"/></Event>
<Event name="MySwingEnd"><Do op="attackDataOff"/></Event>
```

- The HKX holds only the event name (`MyLeftSwing`); which attack data it uses is set in one place in the XML, easy to change later when many clips or movesets use it.
- `duration` is the annotation's `|seconds` (0 to 60, none for no limit). The ends and the value that comes back are the annotation's.
- An animation that is not one of our actions (another mod's, vanilla, OAR) sending the event changes its actor the same way, and the end of that clip gives the value back.

**Which hand's weapon strikes**: the engine decides by the attack data. A dual-wield clip that swings the left hand (`weaponLeftSwing`) with the right hand's attack data still strikes with the right-hand weapon (and its enchantment); with the left hand's attack data it strikes with the left-hand weapon. With Precision installed, Precision strikes with the hand of the swing annotation (`weaponSwing` / `weaponLeftSwing`) or of the collision node, so the hand follows the clip and only the rest of the attack data (damage multiplier, stagger, power attack, perks) follows the name.

### Which name to pick

One attack data sets together whether it is a power attack (the power attack stamina the engine takes at each `HitFrame`), the damage and stagger, the hand (without Precision) and the perks that apply. They cannot be picked apart. The numbers are the vanilla race's (`NordRace`).

**Hand (the weapon and its enchantment)**: each right-hand name has a left-hand pair.

| Right hand | Left hand |
|---|---|
| `attackStart` / `attackStartSprint` | `attackStartLeftHand` / `attackStartSprintLeftHand` |
| `attackPowerStartInPlace` / `Forward` / `Backward` | `attackPowerStartInPlaceLeftHand` / `ForwardLeftHand` / `BackLeftHand` |
| `attackPowerStartLeft` / `Right` | `attackPowerStartLeftLeftHand` / `RightLeftHand` |
| `attackPowerStart_Sprint` | `attackPowerStart_SprintLeftHand` |
| `AttackStartH2HRight` / `attackPowerStartForwardH2HRightHand` (unarmed) | `AttackStartH2HLeft` / `attackPowerStartForwardH2HLeftHand` |

**Perks**: the vanilla perks read the attack data's type (`IsAttackType`). The other conditions, such as the weapon type, are each perk's own.

| Type | Attack data | Perks |
|---|---|---|
| Standing | `attackPowerStartInPlace`, `attackPowerStartDualWield`, `attackPowerStartH2HCombo` | Savage Strike, Devastating Blow, Dual Savagery |
| Forward (forward) | `attackPowerStartForward`, the unarmed forward power attacks | Dual Savagery |
| Forward (sprint) | `attackPowerStart_Sprint`, `attackPowerStart_2HMSprint`, `attackPowerStart_2HWSprint` | Critical Charge, Great Critical Charge, Dual Savagery |
| Back | `attackPowerStartBackward` | Paralyzing Strike, Warmaster |
| Side | `attackPowerStartLeft`, `attackPowerStartRight` | Sweep |
| None | every normal attack | none |

- A power attack (one with a type above) does damage x2 and stagger 1. Except: `attackPowerStartDualWield` damage x1.5 and stamina x0.5, the unarmed forward power attacks stagger 0.5, `attackPowerStartH2HCombo` damage x1.
- A normal attack does damage x1 and stagger 0. Only `attackStart` has a strike angle of 50 degrees (the others 35), so without Precision it hits a little wider.
- Forward and sprint are the same Forward type. Critical Charge and Great Critical Charge also need **the engine to see the actor sprinting at the hit** (`IsSprinting`). They read the sprint state, not the name: sprint data without sprinting gets neither.
- The engine turns the sprint state off as soon as an action plays, so the runtime counts **an action started while sprinting** (the actor sprinted when the engine sent its start event, or when its key went down) as sprinting while its hits are calculated, and only then (1.1.0). Movement, stamina and the graph never see it. The action a transition goes to from it was not started while sprinting.
- Perk overhaul mods may use other conditions.

## NPC attack chains

1.1.0. A vanilla NPC sends its next attack (a light `attackStart`, a power `attackPowerStart…`) inside its attack clip's `AttackWinStart`~`AttackWinEnd` window. Another mod's clips (an MCO moveset, say) carry that mod's window events instead (`MCO_WinOpen`/`MCO_WinClose`), so the NPC never sees a window and strikes once per clip end. Three things chain an NPC's attacks:

1. **Tell the vanilla AI the window**: register `animEvent` on the mod's window events. The NPC's combat AI then sends its next attack inside the window, and the transition on that event takes it.
2. **A transition the NPC chooses itself**, `on="npc"`: as the window opens the runtime reads distance, angle, chance and the target's state and goes straight to the next action, for chains the vanilla AI does not pick (a power attack up close, say).
3. **A combat start**, `<Start combat="npc">`: an NPC that is not attacking asks it every `every` seconds, for an opener such as a gap-closing dash from afar.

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

- A combat start is asked only by an NPC in combat with a living target in its cell, weapon drawn, not attacking, on its feet (not knocked down, staggered or ragdolled) and playing none of our full-body actions, once it has been so for `every` seconds (0.1~60, default 0.5): right after an attack it rests that long first. Its checks read the NPC's combat target as the partner. Several combat starts are tried in file order and only the first that holds starts. It takes no key, event, `target` or `block`, and starts ordinary actions only.
- The vanilla AI's attacks still come: event starts and transitions take them as before.
- An event that starts an action arriving while that action is leaving (past its Exit, blending out) no longer goes to the vanilla graph from 1.1.0: the start waits and plays once the action is gone (up to a second). Before, the event reached the vanilla graph and a vanilla attack played.

## Hearing what became of an NPC's attack event (API)

1.2.4. When an SKSE plugin sends an NPC an event such as `attackStart`, the runtime can tell it what became of that event. NPCs only, never the player. Copy the one file `api/AnimationInjectorAPI.h` from the source repository (its address is in `SOURCE.txt`) into the plugin (MIT). There is nothing to link, and the XML stays as it is.

```cpp
void OnResult(const AnimationInjectorAPI::Result& r, void*) {
    // r.outcome: kStarted, kBuffered or kDropped (r.reason says why)
}
// kPostLoad or later
if (auto* api = AnimationInjectorAPI::Request()) api->AddListener(&OnResult, nullptr);
// Main thread: the same id comes back in OnResult
const auto id = api->Send(npc, "attackStart");
```

| Outcome | Meaning |
|---|---|
| `kStarted` | Taken. `action` is the action that started, `from` the one it was chained from |
| `kBuffered` | Kept. The transition window is not open yet, or the action before is still leaving. Exactly one `kStarted` or `kDropped` follows |
| `kDropped` | Dropped: too early, the window closed, the conditions do not hold, a cooldown, another attack went first, the action it waited in was interrupted, the graph refused it, or a save was loaded |

- Events from other plugins and from the vanilla AI are told too (`source`), and so are the attacks an NPC chose itself through `on="npc"` and `combat="npc"` (`kSelf`).
- The event name must match the XML exactly. A power attack is `attackPowerStartInPlace`, for example, not `attackPowerStart`. `Send` returns 0 when no start or transition of that NPC listens to the name.
- `vanilla` is 1 when the vanilla graph took the event too, so a vanilla attack may play.
- A transition that follows by itself as an action ends (`on="end"`) is not told.

## Upper body or one arm while moving (body)

With `body` an `<Action>` plays on the upper body or one arm only; the legs keep the locomotion, so **the player walks and runs freely while it plays** (drinking a potion, crossed arms, a wave). Third person only.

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

- `body`: `upper` (the spine and everything above it), `rightArm` (the right clavicle to the fingers, the right hand's weapon and AnimObjectR), `leftArm` (the left one, the shield and AnimObjectL), `lower` (the pelvis and legs, 1.1.1). Left out, the action is a full-body action as before.
- With `upper`, **standing plays the whole HKX** (legs and hips too: the HKX's legs carry its leaning upper body), and **moving, the legs are the locomotion's** while the upper body keeps the HKX's pose. Starting to move, the legs go over to the locomotion as the speed rises; stopping, they come back. Sneaking always keeps the locomotion's legs.
  - While moving the upper body takes none of the locomotion's sway, only its turn toward the way it goes (side steps). A lean the HKX makes by tilting COM was held up by its own legs, so it is left out while moving; the spine's own bend stays.
  - The turn between the upper body and the pelvis (a bladed stance) is spread evenly over the three joints pelvis -> Spine -> Spine1 -> Spine2 instead of bending at the waist alone. The chest keeps its heading. Standing, the HKX plays whole.
  - `facing="camera"` (upper body only): the upper body points **where the camera looks**, for actions that aim (a bow, a crossbow, a spell).
    - While it plays the player's body turns toward the camera's heading (about 340 degrees a second). What the body has not caught up yet, and the legs' turn in side or back steps, the upper body takes back (up to 90 degrees).
    - The upper body bends forward or back by the camera's pitch (up to 69 degrees either way).
    - Both are shared by the spine's three bones (Spine, Spine1, Spine2). Make the HKX aim at the player's front (+Y).
    - The default, `facing="legs"`, is the legs' turn above (actions that carry a pose: a charge, a drink, an umbrella). An NPC follows its legs even with `camera`.
  - An arm (`rightArm`, `leftArm`) follows the locomotion's torso: a hand at the mouth moves with the head while walking.
- `lower` (1.1.1) is the other way round: **only the pelvis and legs are the HKX's**, and the spine and everything above it stay what the graph plays (each weapon's stance, an OAR moveset, a `<Locomotion>` tree), so one clip fits every weapon. For example, a planted step that turns a run the other way.
  - Started while moving, the upper body goes on with the locomotion it had (its speed and direction) while the action plays. Started from a run, it stays the run while the legs speed up again afterwards (up to 0.6 s). It goes to the idle when the player lets go of the movement keys during the action (its locomotion slows with the speed and stands still first), or when an NPC does not move on afterwards (1.1.3).
  - The chest keeps the graph's heading, and the heading difference from the HKX's pelvis is spread evenly over pelvis -> Spine -> Spine1 -> Spine2. The arms, hands and weapon are the graph's own.
  - While it plays, the actor moves by **this HKX's AMR annotations** (`animmotion`, `animrotation`), not by the movement keys. While it blends in, the actor keeps the speed it had as the action began, going over to this HKX's movement as it comes in; once it starts blending out, the keys move the actor again at once, as after a full-body action (only the legs' pose blends over `<Exit blend>`). An HKX without them stands the actor still.
  - The locomotion's footsteps (events starting with `Foot`) are held back from half its weight up; only the ones in this HKX's annotations play.
  - It does not start while sneaking (the HKX's standing legs would lift the crouch). `facing` is not used.
  - If the graph leaves the locomotion for another state while it plays (a **clip that plays once** starts, such as another mod's dodge or a vanilla idle), it blends out within 0.2 s at that moment, whichever mod sent the graph there (1.1.8).
  - The end: it starts blending out at its `<Exit at>` time (by default 0.05 s before the clip's end: a lower-body action does not start `blend` earlier as a full-body action does) and returns to the locomotion over `<Exit blend>`, the clip holding its last pose. Upper-body and arm actions start blending out earlier, so that they are gone at their `<Exit at>` time.
  - `<MoveCancel at="seconds" blend>` (lower only, the player's): from that clip time a movement key, held or pressed, starts the blend-out at once (over its `blend`, or `<Exit blend>` without one) and the keys move the player again. Use it for a turn whose clip settles longer than the run should wait: `<MoveCancel at="0.7"/>`. `at` is seconds from the clip's start (not an event, not from the end).
  - `<Rotate from until>` (lower only): the body can turn in that window, as in a full-body action (while a lower action moves the actor the turn is locked, as in one). Without `from` and `until`, the whole clip. Not `locked`.
- The upper body and each arm can play at once (crossed arms with `upper` and a wave with `rightArm`: the right arm is the wave's). A new action on a busy part (a start or a transition) crosses over from the running one at once, over the new action's `enter`.
- End: a clip played once ends at its end (`<Exit at>`); with `loop="true"`, by an end transition (`<Transition key end="true">`), another transition or `maxHold`. A part loop has a `maxHold` only when written, or its default 3 s when it has a charge release (`on="release"`). Blend in and out with `enter` and `<Exit blend>` (0.3 s by default).
- It also ends on: an attack, a block, drawing or sheathing, casting, a jump or the air, a sprint start, a full-body action, ragdoll, knockdown, furniture, a mount, swimming, a switch to first person, death.
- Started during a sprint, it stops the sprint (the player runs) and plays; the sprint key held through it does not sprint again until it is pressed again. An NPC does not start one while sprinting.
- Allowed: `loop` and `maxHold`, `enter`, `<Exit at blend>`, `<Do at>` (clip-time functions), starts (`<Start>` keys, events, condition cards), and `<Transition>`s as a full-body action's: keys, events, press kinds (`press`), on its end (`on="end"`), charge release (`on="release"`), ending (`end="true"`), condition cards. Part and full-body actions transition to each other (charge, below). HKX annotations become events as in other actions (AnimObjects too).
- Not allowed: `<Pair>`, `rig` (creatures), `view="first|both"`, `otherView`, `air`, `attack`, `block`, `<Rotate>` (but on `lower`, above), `<IFrame>`, `<HyperArmor>`, `<TimeScale>`, `<Cost>`, `<MoveCancel>` (but on `lower`, above), `<QTE>`, `<Camera>`, movement transitions (`on="move"`: it plays while moving), a `blend` on a transition into or out of a part action (the destination's `enter` crosses), transitions between a pair and a part action, and a QTE result or `partnerTo` naming a part action.
- Leave `FootLeft` and `FootRight` annotations out of an upper-body HKX: the locomotion makes the footsteps.

### Charging with part actions

Each of a charge's three actions (start, hold, release) has its own part. With the start and the hold on the upper body the player **charges while walking**; with the release on the whole body they stop and let it go.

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

- On the same part (start -> hold) the upper body crosses over without a break, over the destination's `enter` (0.3 s by default).
- Part -> whole body (hold -> release): the full-body action starts and the upper body blends out over the release's `enter`.
- Whole body -> part: the part action blends in while the full-body action leaves through its own `<Exit blend>`.
- To another part (upper -> right arm): the running part blends out and the new one blends in.
- `maxHold` counts from the press of the start key (as a full-body charge's); past it the key counts as released and the release goes.
- An attack, a block, a jump and the like during the charge end the part action there, without a release.

### Other locomotion while an action plays (OAR signals)

While an action with `signal` plays, its actor's graph variable `bAI_<signal name>` is true. An Open Animation Replacer (OAR) submod that swaps the walk and run files on that variable gives an action **its own locomotion set** (walking with a charge walk while charging, say) without growing the behavior graph.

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

- Here all three actions turn on `bAI_MyBow_Charge`. It stays true without a break while actions of the same signal follow one another, and is false once the last one ends.
- Names: 1–32 letters, digits or `_`. On ordinary actions (`<Action>`, whole body or part); not on pairs or creature actions.
- Every mod shares the names: another mod's action of the same name is the same variable and turns it on too. Put your mod's name in front (`MyBow_Charge`).
- On: a full-body action while it plays (off once it starts blending out), a part action while it blends in, plays, or waits on its part for its turn.
- Off: in the frame the action ends, whichever way (its end, a key release, a transition to another action, a hit, a stagger, a ragdoll, death, the ways a part action ends by itself above). A load starts every signal false.
- For a different locomotion set per stage, split the names (the start and the hold `MyBow_Charge`, the release `MyBow_Shot`).
- Cost: one bool variable in the character graph per signal. The runtime looks only at actors a signal action started on, and writes only when a value changes.
- Vanilla states such as blocking or sprinting need no signal: use OAR's own conditions (IsBlocking and so on).

The OAR submod's `config.json` (the locomotion HKX files it replaces go in its folder under their own names):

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

- `interruptible` makes the swap happen mid-walk when the signal changes (OAR checks a playing clip's conditions every frame); `blendTimeOnInterrupt` is how long the swap takes.
- Female characters' unarmed locomotion plays the files in the `female\` folder (`female\mt_walkforward.hkx` and so on). To swap theirs too, put a `female\` folder in the submod folder with the files under the same names.

## Creature actions

An `<Action>` with `rig` is played by that creature on its own. Example: `<Action id="Howl" rig="wolf" clip="animations\MyMod\howl.hkx">`.

- `rig`: a creature name such as `wolf` `bear` `sabrecat` `troll` `draugr` `werewolf` `vampirelord` (the same list as a pair's `FindPartner rig`). Without it the action is the character's. Creatures sharing a folder and skeleton play it together (`wolf` and `dog`, `draugr` and `skeleton`): filter with a race condition for one of them. The editor writes this value itself from the HKX.
- `clip`: a creature action's clip is relative to **that creature's folder** (`meshes\actors\canine\` for wolves, `meshes\actors\bear\` for bears). A character action's stays relative to `meshes\actors\character\`.
- Starting: on an event the creature sends, `<Start event="…" to="…">`. Key and game-control starts play a creature action when the player is a werewolf or vampire lord. A start never plays an action whose `rig` is not the actor's, so one file can hold character and creature actions together.
- Available: `loop`, `enter`, `<Exit>`, `<Transition>` to an action of the same `rig`, `<Rotate>` `<IFrame>` `<HyperArmor>` `<MoveCancel>` `<Cost>`, clip-time features (`<Do at>`) and event features, the conditions every actor has, `block`.
- Character actions only: `view` `otherView` `air` `attack`, `<QTE>` `<Camera>` `<CarryRelease>`, `<Do op="hide|show|fireArrow">`. A `<Transition>` to an action of another skeleton family is refused too.

### Pairs a creature starts

A `<Pair>` with `rig` is started by that creature (a creature kill move). Its partner is a character only (no `FindPartner rig`, or `character`).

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

- `clip`: relative to **the character's folder** (`meshes\actors\character\`), as for a pair a character starts. Both read the one HKX holding both roles, with the same roles: the creature starting it is the `NPC` side, the character partner the `2_` side.
- Creatures sharing its folder and skeleton start it too (a dog for `wolf`).
- Not available: everything a creature action may not have, `<Carry>`, a pair between creatures. A `<Transition to>` goes to an action of the same skeleton family, a `partnerTo` to a character action.

## Pairs

An action two people do together is a `<Pair>`. Its HKX is one paired HKX holding both roles (the one who starts it and the partner). In combat, F starts the pair with the actor in front.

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

- `<FindPartner range angle>`: finds a partner within that distance and angle ahead (default 150 and 60).
- To start on an event another mod sends, write `<Start event="Name" target="combatTarget" to="…">`.
- An event start plays on the actor that sent the event, the player or an NPC alike. For one of them only, give the start a common condition `<Check kind="actorType" option="player"/>` (or `npc`). The `actor` attribute of 1.1.0 and before is read and ignored (both).
- To replace a vanilla action, start on its event and name the same event in `block`, e.g. on a blocked hit `<Start event="blockHitStart" block="blockHitStart" to="…">`. While the action can start, the vanilla graph does not get the event and this action plays (not with a `chance` condition). A start that only a vanilla stagger keeps out (`actorStatus="staggered"` with `not="true"`) keeps its event from the vanilla graph too, and nothing plays (1.2.2). An event an NPC sends is the same. `<Action block="…">` blocks while that action plays; a key or control start's `block` is the player's only.
- While an action plays that has a `<Transition event>` on an event, that event is the transition's and a `<Start>` on the same event does not start (the rule keys follow). Before its window opens a buffered transition keeps it and goes when the window opens; after it closes nothing happens. When that `<Start>` names the event in `block` and its conditions pick an action, the vanilla graph does not get the event either, and the same holds when the action it picks plays already (1.2.3, with a `chance` condition too). For example a `<Transition event="blockHitStart" from="0.1">` inside a block hit action for a block hit after block hit.
- `subject="partner"` on a condition checks the partner. Conditions that are the same whoever is asked (`chance` `gameHour` `weather` `global` `movementDirection` `space` `ground` `heldTime` `held`) do not take it.
- Pairs play in third person by default (started in first person, the view switches to third person and back when the pair ends). With `<Pair view="both">` and a first-person HKX at the same path under `_1stPerson`, the pair plays in first person while the player is in first person. `view="first"` is a pair that starts in first person only and needs the first-person HKX alone (a paired HKX holds both roles, so the partner plays that file too; without it the pair does not start). `both` needs both the third-person and the first-person HKX. Carries are third person only. A pair ends when either actor dies or ragdolls while it plays. The exception is a partner the pair itself lets go: one killed by the paired HKX's own `2_KillActor` annotation (1.0.8 or later), or one thrown by the pair's own ragdoll function (an `op="ragdoll"` event or clip time of the partner, 1.1.7 or later). As in a vanilla kill move, only the partner leaves the animation and the starting actor plays its clip to the end, so later annotations such as `NPCEndAnimatedCamera`, `NPCPairEnd` or a weapon `show` still arrive. A ragdoll from outside the pair (a hit) still ends it. Invulnerability, stagger resistance and such in a pair are clip-time features, like `<Do at op="iframeOn">`.

### Carry ragdoll

How a target lifted by a carry (`<Carry target="physics">`) sways under physics is set by one file per lift action: `Ragdoll\<lift action id>.xml` next to that action's XML (e.g. `GrappleCarryLift` in `Grapple\Grapple.xml` → `Grapple\Ragdoll\GrappleCarryLift.xml`). The game reads it again at every pickup, so an edit made while the game runs applies from the next lift. Without the file, or with an error in it, the game's own ragdoll values (vanilla) are used (the error is logged, and the checker checks this file along with the action XML). The editor's carry item makes it.

```xml
<?xml version="1.0" encoding="utf-8"?>
<Ragdoll rig="character" version="1">
  <Motion follow="1" gravity="4" drag="10" spin="10" inertia="10"/>
  <Body bone="NPC COM [COM ]" simulate="false"/>
  <Body bone="NPC Spine2 [Spn2]" simulate="false"/>
  <Body bone="NPC L Thigh [LThg]" simulate="true" cone="40" twist="-15 15"/>
</Ragdoll>
```

| Element | Attributes |
|---|---|
| `<Ragdoll>` | `rig` (the lifted target's rig; another rig's file is not used) `version="1"` |
| `<Motion>` | `follow` (share of the carrier's speed change given to the body at once, 0~1) `gravity` (gravity factor 1~4) `drag` (air drag 0~10) `spin` (spin damping 0~10) `inertia` (rotational inertia factor 1~10) `friction` (joint friction 0~100; left out, vanilla) |
| `<Body bone>` | One per bone carrying a ragdoll body. `simulate` (false: it never sways on its own; below a body that sways, its joint stays at its first angle and it moves along, and below bodies that all stay out of physics it follows the lift pose), that body's own `drag` `spin` `gravity` `inertia` `friction`, the joint to the body above: `cone` (0~180 degrees), `plane` and `twist` ("minimum maximum" degrees), its axis bone `swingFrom`. Joint values left out keep the vanilla joint |

## QTE

A QTE shows on screen during an action, and the result leads to a different action.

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

- `type`: `splitArc` `timingBar` `rotatingNeedle` (timing), `holdRelease` (hold, then release), `rapidPress` (rapid presses, `pressCount`), `keySequence` (keys in order).
- Results are `<Success>` `<Failure>` `<Perfect>`, each with `to` (the next action) or `event` (an event to send).
- To show two QTEs at the same moment, give them different `channel` values. On the same channel only the first one shows.

## Key names

- Keyboard (`key`): `A`~`Z`, `0`~`9`, `F1`~`F12`, `Space` `Enter` `Tab` `Esc` `Backspace` `LShift` `RShift` `LCtrl` `RCtrl` `LAlt` `RAlt` `CapsLock` `Up` `Down` `Left` `Right` `Home` `End` `PageUp` `PageDown` `Insert` `Delete` `Num0`~`Num9` `NumEnter` `NumPlus` `NumMinus` `NumMul` `NumDiv` `NumDot` `Minus` `Equals` `LBracket` `RBracket` `Semicolon` `Apostrophe` `Grave` `Backslash` `Comma` `Period` `Slash`, mouse `Mouse1`~`Mouse7` `MouseWheelUp` `MouseWheelDown`
- Gamepad (`gamepad`): `A` `B` `X` `Y` `LB` `RB` `LT` `RT` `LS` `RS` `Start` `Back` `Up` `Down` `Left` `Right`
- Game controls (`control`, in place of `key` and `gamepad`): `jump` `sprint` `sneak` `activate` `readyWeapon` `shout` `rightAttack` `leftAttack` `togglePOV` `run` `toggleRun` `autoMove` `wait` `favorites` `tweenMenu`. They follow the player's key bindings, and when such a press starts an action, the game's own action (the actual jump and so on) does not happen. The same holds for a `key` or `gamepad` bound to a game control (1.1.0): a start on `key="Mouse1"` (right attack) does not cast the right-hand staff too.

Key names are physical keys, whatever the keyboard input language.

### Press kinds (`<Start press>`, `<Transition press>`)

| `press` | Starts |
|---|---|
| `down` (default) | the moment it goes down, without waiting |
| `tap` | the moment a short press comes up; when the same key also has a `double`, once the wait for a second press is over |
| `double` | at the second of two quick presses, the moment it goes down. A held second press is still a `double` |
| `hold` | the moment it has been held past the hold time, without waiting for the release |

- The times are in `AnimationInjector.ini` under `[Input]`: `fPressHoldTime` (shorter is a `tap`, longer a `hold`; default 0.2 s) and `fPressDoubleWindow` (from the first release to the second press; default 0.25 s).
- A key waits only for the kinds it has. The conditions (movement direction and the rest) are read when it goes down; when no kind could start then, it does not wait. The movement direction is the one of the first press.
- The same key's `down` starts are tried first; one that starts takes the press whole.
- A game control's press (or a `key` or `gamepad` bound to one) that no start takes goes back to the game, late by the wait. Example: `<Start control="jump" press="tap" to="Dodge"/>` dodges on a short press and still jumps on a long one.
- Game controls that open a menu (`wait` `favorites` `tweenMenu`) open it the moment they go down, so they take `down` only.

**Press kinds on a transition (1.0.8 or later)**: a key transition (`<Transition key|gamepad|control>`) takes the same `press`. The playing action tells its transition keys apart the way a start's key is.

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

- One key can have one transition of each kind. `down` (the default) goes the moment the key goes down, so it cannot share its key with another kind (use `tap`).
- Not for `event` or `on` transitions.
- The waits are a start's: a `tap` on release (after the wait for a second press when the key also has a `double`), a `hold` at the hold time, a `double` at its second press.
- A condition card's movement direction is the one of the first press (even if the movement key is up when the kind is known).
- While the action is on its way out (its exit blend), or when it ends before the kind is known, the press goes to the key's `<Start>` as the kind it turned out to be. A `tap` or `hold` no start takes goes to the `down` starts.

## Locomotion

`<Locomotion>` smooths vanilla's locomotion blends and gives the weapons that borrow another weapon's locomotion in vanilla one of their own. Vanilla's blend of the walk and run by speed (its slots, weights and playback rates) changes only with a `<Walk>` or a `<Run>` (see "Walk and run played apart" below).

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="LocomotionRework">
  <Locomotion>
    <Tree weapon="2HW" use="own"/>
    <Tree weapon="H2H" use="own"/>
  </Locomotion>
</AnimationSet>
```

- `<Locomotion/>` alone applies to every weapon state. Only `<Walk>`, `<Run>` and `<Start>` take numbers.
- Holding the direction on a stop: in vanilla the direction value changes while stopping, so the stop blend sweeps through other directions' animations. With a `<Locomotion>`, a stop keeps the direction it was moving in.
- A cross blend on a turn to the opposite way (see "Turning to the opposite way" below).
- Turning while walking: the engine changes the direction value in about 0.08 s even when walking, so the direction blend seems to cut from one direction to the next. With a `<Locomotion>`, at walking speeds (60 to 200 units per second) the direction blend follows the direction value with a 0.15 s time constant (a 45 degree turn is nearly done in 0.45 s). Running, starting, stopping and opposite turns are unchanged.
- `<Except set="…"/>` (a child of `<Locomotion>`, one per set): leaves that weapon state vanilla, with no direction hold or cross blend. `set` is `1HM` (one-handed and unarmed drawn), `2HM` (greatsword), `2HW` (two-handed axes and hammers), `H2H` (unarmed), `Bow`, `CrossBow`, `Magic` (magic readied), `MagicCast` (moving while casting), `Sheathed`, `Sneak`, and for moving while blocking `Block1HM` (one-handed, unarmed, magic), `Block2HM`, `Block2HW`, `BlockH2H`, `BlockBow` (bow and crossbow), `BlockSneak`. `2HW`, `Block2HW`, `H2H` and `BlockH2H` exist only with that weapon's `<Tree use="own">`.
- Vanilla's clips and files are not changed, so animations replaced through OAR are followed. NPCs that use the same graphs get it too.
- `<Tree weapon="…" use="…"/>` (a child of `<Locomotion>`, one per weapon): gives a weapon that borrows another weapon's locomotion tree in vanilla one of its own. There are two such weapons.
  - `weapon="2HW"` (two-handed axes and hammers): vanilla plays the 2HM direction ladders on its legs only and a direction-less walk/run blend on its arms. `use="2HM"`: moving and sneaking both use the greatsword's (2HM) ones. The axe or hammer is held like a greatsword while moving. `use="own"`: builds a 2HW tree laid out like 2HM's. Sneaking is like 2HM's: sneak legs, this tree's upper body.
  - `weapon="H2H"` (unarmed): vanilla plays the one-handed tree whole. `use="own"` makes a copy of that tree for unarmed alone and points the unarmed state at it. One-handed weapons are unchanged. Unarmed sneaking plays the common sneak tree and is not changed.
  - The files of `use="own"`: each slot of the tree plays the original file's name with its prefix replaced, `meshes\actors\character\animations\2HW_<name>.hkx` (from the 2HM files, for example `2HW_RunForward.hkx`) or `H2H_<name>.hkx` (from the 1HM files, for example `H2H_RunForward.hkx`), when that file exists, else the original file. Foot sync and footsteps come from the file's own `FootLeft` and `FootRight` annotations, so every file needs both.
  - Keeping the feet on the ground: an own file plays in the original file's slot at the same rate and mixes with the other slots as in vanilla. The mixed slots play together at a shared cycle length, so for the feet to hold, make both the file's **ground speed** (the speed a planted foot slides back at) and its **cycle length** (each foot once) the original file's. With only one of them matching, the feet slide while the slots mix. A file that plays alone under `<Walk>` or `<Run>` is made at the declared speed instead. The original files' ground speeds (game units per second) and lengths (seconds):

    | Original file | Forward | Forward diagonals (right, left) | Sides (right, left) | Backward diagonals (right, left) | Backward |
    |---|---|---|---|---|---|
    | 1HM walk | 58.5 · 1.567 | 56.8 · 1.500 / 54.7 · 1.500 | 52.8 · 1.467 / 52.9 · 1.500 | 38.7 · 2.067 / 44.8 · 1.767 | 45.5 · 1.767 |
    | 1HM run | 351 · 0.633 | 351 · 0.633 | 351 · 0.633 | 285.2 · 0.667 | 285.2 · 0.667 |
    | 2HM walk | 58.5 · 1.533 | 58.5 · 1.533 / 58.5 · 1.533 | 52.7 · 1.433 / 52.9 · 1.467 | 45.5 · 1.767 | 45.5 · 1.767 |
    | 2HM run | 351 · 0.633 | 351 · 0.633 / 351 · 0.600 | 351 · 0.600 / 351 · 0.633 | 285.2 · 0.633 / 285.2 · 0.667 | 285.2 · 0.667 |

    A file with another stride is fitted by stretching or shrinking its time, keeping its poses, until the mix at the normal walk and run speeds moves the feet as fast as vanilla's. Not every length fits. Travel annotations (`animmotion`) are not read.
  - A side walk mixes at the normal speed with the side run slot (`1HM_RunStrafeLeft/Right`, `2HM_RunStrafeLeft/Right`), about 40%. That slot follows the same rule and plays a file such as `H2H_RunStrafeLeft.hkx` or `2HW_RunStrafeRight.hkx` when it exists, so a mod that uses the side directions should ship those files too (without them the original weapon's arms show in the mix).
  - `use="own"` for unarmed (`weapon="H2H"`) also makes the arms follow the movement animation while moving. In vanilla, unarmed takes only the legs and torso from the movement animation and holds the arms in one fixed pose (`H2H_LocoMotionPose.hkx`). The unarmed standing pose, sprinting, first person and moving while blocking are unchanged. A direction without an `H2H_` file plays the one-handed animation, arms included, so a mod that uses the unarmed tree should ship the files of every direction it means to use.
  - Moving while blocking gets the same tree, so that weapon walks with these files instead of the original weapon's legs (blocking uses the lower body only, and the upper body is the block pose).
- One file in the whole game declares it: `SKSE\Plugins\AnimationInjector\Locomotion\Locomotion.xml` (names ignoring case). That file holds the `<Locomotion>` and nothing else (with an action or an event registration in it the whole file is skipped). A `<Locomotion>` in any other XML is not read, and the log says so.
- When two mods ship one, the files share a path, so the mod manager's (MO2 and others) higher-priority mod's file is used whole. An own tree's HKX files follow the same priority. Put the mod's name in the `AnimationSet`'s `id` (the log names whose file it is).
- Comparing with vanilla: set a key at `[Debug] iLadderToggleKey` in `AnimationInjector.ini` to switch it on and off in game. Off, the own trees (`<Tree use="own">`) go back to the vanilla trees and the direction hold stops. The key does not turn off the movement speeds of `<Walk>` and `<Run>`.

### Walk and run played apart (`<Walk>`, `<Run>`, 1.2.0)

Vanilla mixes some of the run into a walk and some of the walk into a run. The feet of the two animations step at different speeds, so they slide by as much as the two mix. `<Walk>` and `<Run>` set the movement speed, and a file made at that speed plays alone with nothing mixed in. Both are optional, and one can be used without the other.

```xml
<?xml version="1.0" encoding="utf-8"?>
<AnimationSet version="6" id="WalkAndRun">
  <Locomotion>
    <Walk speed="120" blend="0.3"/>
    <Run speed="320" blend="0.3"/>
  </Locomotion>
</AnimationSet>
```

- `speed` (required, 1 to 1000): the speed the player and NPCs walk or run at in **every direction**, in game units per second. Vanilla walks at about 80 and runs at about 370 forward and sideways, about 200 backward.
  - Sprinting, sneaking, swimming, riding, aiming a bow and moving while attacking keep vanilla's speeds.
  - Moving while blocking is a walk at the `<Walk>` speed, in run mode too. Without a `<Walk>` it is vanilla's.
  - Movement speed effects and the slowdown from equipment weight (running) multiply this speed as in vanilla.
  - The speed also applies to the weapon states left out with `<Except>`.
- `blend` (0 to 2 seconds, 0.3 by default): how long the two animations blend on the way into that gait. A run turning into a walk uses `<Walk>`'s value, a walk turning into a run uses `<Run>`'s. With only one of them declared, its value is used both ways.
- **Annotation**: a walk file that plays alone carries the annotation `AI_WalkSplit`, a run file `AI_RunSplit` (ignoring case, at any time). A file replaced through OAR is judged by the annotation inside it.
  - A file without the annotation mixes as in vanilla. The movement speed changes for it too, so the feet of a file made at vanilla's speed can slide more than before.
  - Do not just add the annotation to a file made at vanilla's speed. The planted foot must move back at `speed` for the feet to hold. The file plays alone, so its cycle length is free.
  - Leave it out of `RunStrafe` files (that slot does not play alone).
- The playback rate of the animation stays the same when an effect or weight changes the movement speed.
- In a weapon state left out with `<Except>`, a file with the annotation mixes as in vanilla too.

### Start files (`<Start>`)

When an actor begins to move, vanilla blends from the standing pose straight into the walk or run cycle. The body already moves during that blend while the feet do not step yet, so they slide. `<Start>` plays a start file for the direction once before the cycle, for the player and NPCs.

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

- `set` (required): `1HM`, `2HM`, `2HW`, `H2H`, `Bow`, `CrossBow` or `Magic`, one line per set. It covers moving with the weapon drawn (moving with it sheathed and sneaking stay vanilla's).
- `blend` (0 to 2 seconds, 0.1 by default): how long the standing pose blends into the start file.
- `<Walk>` and `<Run>` are both needed. `2HW` and `H2H` need their `<Tree … use="own"/>`, and a set left out with `<Except>` can not have one.
- **Files**: the cycle file's name with `Start` after `Walk` or `Run`. `Animations\2HM_WalkLeft.hkx` gives `Animations\2HM_WalkStartLeft.hkx`, `Animations\2HM_RunLeft.hkx` gives `Animations\2HM_RunStartLeft.hkx`. Eight directions of walking and eight of running make 16 files a set. Magic's begin with `Mag_`, the crossbow's with `DLC01\CrossBow_`.
  - A set needs all 16. With one missing, the log warns once and the set moves without start files.
  - A moveset's own files replace them through OAR under the same names.
- **Annotation**: the cycle file a start leads to carries the annotation `AI_WalkStart` (walk) or `AI_RunStart` (run) at 0 seconds. A cycle file without it plays as before with no start, so a moveset without start files moves as it did.
- **Making a start file**
  1. The first frame is the standing pose, the last frame the cycle file's first frame.
  2. The eight walks have the same length and step with the same foot first, and so do the eight runs. When the direction changes during a start, the new direction's file goes on from the same time.
  3. The engine moves the character, so fit the feet to its distance (game units).

     | After the start | 0.1 s | 0.2 s | 0.3 s | 0.5 s |
     |---|---|---|---|---|
     | Walk 120 | 8 | 20 | 32 | 56 |
     | Run 320 (307 in fact, with equipment weight) | 8 | 28 | 58 | 119 |

  4. Give it `FootLeft` and `FootRight` annotations like the cycle file.
- When an attack or a jump ends while the actor is moving, the cycle goes on without a start file.
- At a speed between walking and running (a controller stick, NPCs) the nearer gait's start file plays.

### Turning to the opposite way

- With a `<Locomotion>`, a turn to the opposite way (forward and back, left and right) cross-blends the locomotion from the pose at that moment for 0.2 s. Nothing to write for it.
- **Turn actions**: when the player runs one way (run or sprint, not sneaking) and presses the opposite way, the runtime sends an event: `AI_Turn_RightToLeft` from right to left, `AI_Turn_LeftToRight` from left to right, `AI_Turn_ForwardToBack` from forward to back, `AI_Turn_BackToForward` from back to forward. It goes at the key press, before the engine slows down, so the HKX plays everything from the braking to the push-off the other way. Keep the actions it starts in an XML other than the `<Locomotion>` one.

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

  - Speed: 250 or more forward and sideways, 160 or more running back (running back is about 200, walking back about 80). Never while walking.
  - Left and right only while running sideways, forward and back only while the body moves the way the keys point (running back then forward, running forward then backing off). A character that runs toward where it faces (True Directional Movement's directional setting and the like) turns its body instead, and gets no event.
  - The other key must come within 0.15 s of letting go of the first; none is sent again within 0.4 s.
  - Give it an `enter` (about 0.1 s). Straight in from the running pose it jumps in one frame depending on where the feet are (0.12 s took one frame's movement from 68~135 to 16~21).
  - The HKX: start from the pose of running the first way, end in the pose of running the other way, with the travel in it (root motion). When it ends, the locomotion takes over over its `<Exit blend>`.

## Checking a file

`AnimationInjectorXmlCheck.exe`, in the Animation Injector Editor download, checks a file outside the game with the same rules the game reads by.

```
AnimationInjectorXmlCheck.exe "path\MyMod.xml"
```

`Valid: …` means the game can read the file. With an error, it says which element (for example `/AnimationSet/Action/MoveCancel`) is wrong and how. A file the game did not read leaves the same reason in `AnimationInjector.log`.

Action ids belong to their file (its `AnimationSet id`), so several files may use the same `id` without one replacing another. When two files use the same `AnimationSet id`, the actions of the one whose path sorts later are kept apart and the log warns.
