# Animation Injector

**Version 1.2.4** · [한국어](README.md)

Adding a new animation usually means patching the behavior graph with a tool such as Nemesis or Pandora. Animation Injector is an SKSE framework that skips that step.

You describe in an XML file which HKX animation plays, when, and under what conditions. The game reads the XML at startup and plays your animations. Adding or changing animations never requires running a behavior tool again.

Animation Injector does not replace or change mods made with Nemesis, Pandora or OAR. It only runs mods written for Animation Injector, and your existing behavior mods keep working alongside it as they are.

**Apart from the paired animation fixes below, this mod does nothing by itself.** Install it together with animation mods made for Animation Injector.

- **Users**: animation mods made for Animation Injector work as soon as you install them, with no Nemesis or Pandora run.
- **Modders**: bring new animations into the game by writing XML, without patching the behavior graph.

## How it works

Animation Injector leaves the vanilla behavior graph as it is and plays new animations on top of it, for example when an animation event fires or a hotkey is pressed. It can also take over a vanilla event and play your animation instead of the vanilla reaction (for example on a blocked hit).

To play a stop animation after sprinting, for instance, use the `sprintStop` event, which fires when a sprint ends, as the trigger. [This video](https://www.youtube.com/watch?v=H0bTLvZqs0Q) shows how to build that XML in Animation Injector Editor.

## Requirements

- [SKSE64](https://skse.silverlock.org/)
- [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444) (the one for your game version)
- Skyrim SE/AE. Tested on 1.6.1170. VR is not supported.

## Installation

Install with a mod manager (MO2, Vortex, ...). If you edited the INI, note your values before overwriting it with an update.

## What it can do

Action mods combine these features into actions.

| Area | What |
|---|---|
| Starting | Keyboard and gamepad keys, game controls (Jump, Sprint, ...; they follow your key bindings), animation events. For the player and NPCs. A key can tell the moment it goes down, a tap, a double press and a hold; a game control press no start takes goes back to the game (e.g. tap Jump to dodge, hold it to jump). Transitions on an action's end, on a key's release and on a movement change, looping clips and a held-time condition make charge attacks (moving ones too, by directional dash loops) |
| Chaining | Move on to the next action on a key press or an event; cancel by moving or by another action. A press before the window opens can be kept from a set time in the clip, and a transition can have a cooldown before it goes again |
| NPC attacks | Let the vanilla NPC AI pick its next attack inside an action's window (by handing it an animation event), let an NPC pick the next action itself in each window (distance, angle, stamina and chance checks), and let an NPC in combat that is not attacking start an action every few seconds (a gap-closing lunge, say) |
| Conditions | Play a different action by weapon, movement direction, being in the air, stamina, equipment, race, the previous action, the foot last set down (a stop for each foot), the hit just taken (normal, power attack, blocked and more), a graph variable (a value another mod sets by HKX annotation), the distance to the other actor from the weapon's tip, weather and more |
| During an action | Invulnerability, stagger resistance, keeping the guard up (while the block key is held, the block stays up through the animation after a blocked hit), turning, time scale, stamina, magicka and health costs, strikes, firing arrows, spells, ragdoll, sounds, camera shake and more |
| HKX events | Register features on the animation events any HKX sends (other mods' and vanilla ones too). An HKX annotation `AI.Command\|values` runs at its time with no registration |
| Pairs | Actions two people do together. Both are lined up in position and facing when it starts, and their positions are corrected when it ends |
| Carrying | Lift someone, carry them and put them down. How a target swinging under physics moves is set per lift action by a ragdoll file beside the XML (vanilla without one) |
| QTE | Six kinds: timing, rapid presses, hold and release, key sequences and more. Each result can lead to a different action |
| View | Third- and first-person actions and pairs; switching from first to third person to play one |
| Body parts | Play on the upper body or one arm while moving. The upper body keeps the clip's pose whatever the legs' tilt and sway, and the whole clip plays while standing. The upper body can face where the camera looks (aiming). Works with charges and transitions |
| Grip hold | Keep the weapon in a hand where it is at that moment after the action ends (right, left or both hands; third or first person). Sheathing or changing equipment lets go |
| Attack data | Change an action's attack data (damage multiplier, stagger, power attack, which hand's weapon strikes) from an HKX annotation or a registered event. When OAR swaps the same action's HKX per moveset, a clip that swings the left hand names its own attack data |
| Scabbard sync | While a clip draws or sheathes a weapon, the scabbard keeps the distance and angle to the weapon that the HKX was made with. Set per animation by the HKX annotation `AI.SheathSyncOn\|scabbard bone\|holding node\|blend` |
| Locomotion | One file, `Locomotion\Locomotion.xml`: a stop keeps the direction it was moving in (the stop blend no longer sweeps through other directions), and a turn to the opposite way cross-blends from the pose at that moment. Two-handed axes and hammers and unarmed get locomotion trees of their own (their files made at the original files' ground speed and cycle length). Walking and running speeds can be set, with files made at them played apart, not mixed (`<Walk>`, `<Run>`). A start file for the direction can play first as movement begins (`<Start>`). Switching to the opposite way while running sends a turn event (`AI_Turn_RightToLeft`, `AI_Turn_LeftToRight`, and `AI_Turn_ForwardToBack`, `AI_Turn_BackToForward` forward and back) to play a turn action |

Pairs and carrying work in third person only.

## Paired animation fixes

These two fixes apply to vanilla kill moves and other mods' paired animations too, not only to this mod's pairs.

- **Start alignment**: the victim stays where it is and only turns toward the attacker; the attacker moves onto its mark.
- **End position**: when an animation's root bone moves away from the actor, for example one that ends walking off, the actor normally snaps back to where it started as the animation ends. This mod leaves the actor where the animation ended instead.

To use them for this mod's pairs only, set `iNativePairAlignment` and `iPairEndPosition` in the INI to 1; set them to 0 to turn them off.

## Making an action mod

Actions are defined in XML files, written by hand or made in Animation Injector Editor, a tool for mod authors. In the editor, place HKX files as cards and connect them; it writes the XML the game reads and the mod folder. Players don't need the editor, only Animation Injector and the animation mods that use it.

- Use only English letters, digits and common symbols in the file and folder names of HKX paths. The game cannot find files under non-English paths.
- Restart the game fully after changing an XML or HKX file.
- If an XML file has any error, none of its actions are added. The reason is in the log.

To write the XML by hand, see `XML_GUIDE_EN.md`.

An SKSE plugin can hear whether an attack event sent to an NPC was taken, kept or dropped, with one header file (see the API section of `XML_GUIDE_EN.md`).

## Settings

Set in `SKSE/Plugins/AnimationInjector.ini`. With [SKSE Menu Framework](https://www.nexusmods.com/skyrimspecialedition/mods/120352) installed they can also be changed in game under `Animation Injector > Settings`, which saves them to the INI. An INI edited by hand, or a change to an entry marked `*`, applies after restarting the game.

| Entry | Default | Meaning |
|---|---|---|
| `bAimPitch` | true | In attacks made for it (such as NBTP - MCO's), the upper body leans back or bends forward to where you look, reaching higher and lower targets |
| `bBlockCancel` | false | Blocking ends your attack at any time, except a block pressed within 0.2 s of the attack key |
| `fPressHoldTime` | 0.2 | Seconds that separate a tap from a hold |
| `fPressDoubleWindow` | 0.25 | Seconds within which a second press makes a double press |
| `bFollowTDM` | true | Movement direction conditions and an action's rotation window follow True Directional Movement's settings |
| `iNativePairAlignment` | 2 | Lining up position and facing when a pair starts. 0 off / 1 this mod's pairs only / 2 all pairs (killmoves included). |
| `iPairEndPosition` * | 2 | Position and facing correction when a pair ends (not in first person). 0 off / 1 this mod's pairs only / 2 all pairs |
| `bOrdinary` * | true | Preload the animations of single-actor actions too (pairs are always preloaded) |
| `bLoadingProgress` * | true | Show preparation progress and the engine limits (graph nodes, animations) when the game starts and a save loads. Amber from 90%, red when something was left out. The graph bar spans twice the vanilla limit (65,535) with a mark at the limit; the part past it is purple (`extended`) when the graph was renumbered, red when it could not be. Shown even with no action XML installed |
| `bNodeIdRenumber` * | true | When many behavior mods take a graph past 65,535 nodes, give every state machine its own node id so the game does not crash, and this mod's actions are not left out. SE 1.5.97 and AE |
| `bDebug` | false | Detailed log. Turn it on only to report a problem |

## Compatibility

- Tested with OAR, AMR, Precision and MCO/BFCO. Not every combination of mods is guaranteed.
- With True Directional Movement installed, movement direction conditions and an action's rotation window follow TDM's settings. To turn this off, set `bFollowTDM = false` in the INI.
- A pair ends if the partner dies or falls during it.
- Action names belong to their XML file (its AnimationSet ID), so two action mods using the same name do not overwrite each other. If two XML files use the same AnimationSet ID, the later file is loaded on its own and the log warns.

## Reporting a problem

1. Set `bDebug = true` in the INI and restart the game (or turn on Detailed log on the in-game settings page).
2. Reproduce the problem.
3. Send `Documents\My Games\Skyrim Special Edition\SKSE\AnimationInjector.log` (`AnimationInjector.previous.log` for the run before). For a crash, also send your crash logger's log. Say which action mods you use and which action you did last.

If the game closes before the main menu with no crash log, launch it once more and send `AnimationInjector.log`. The second launch writes `[Startup]` lines saying where the first one stopped and what Windows recorded about it (the faulting module and exception code).

The same log always lists the SKSE plugins installed with it and their versions (`[Plugins]`), and, once the first save has loaded, each of our hooks another mod has layered over and that mod's name (`[HookWatch]`). A problem that shows up only alongside another mod is checked against this.

## Credits

- **SKSE Team**: [Skyrim Script Extender](https://skse.silverlock.org/)
- **meh321**: [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444)
- **Ryan McKenzie**: [CommonLibSSE](https://github.com/Ryan-rsm-McKenzie/CommonLibSSE)
- **CharmedBaryon**: [CommonLibSSE-NG](https://github.com/CharmedBaryon/CommonLibSSE-NG)
- **alandtse** and contributors: [CommonLibSSE-NG](https://github.com/alandtse/CommonLibVR/tree/ng) (the version this mod is built with)
- **SARDONYX**: [serde-hkx](https://github.com/SARDONYX-sard/serde-hkx) (HKX reading in the editor)
- **Lukas Cone (PredatorCZ)**: [HavokLib](https://github.com/PredatorCZ/HavokLib) (spline animation decompression in the editor, ported)
- Libraries: pugixml, spdlog, fmt, rapidcsv, DirectXTK, DirectXMath, xbyak, hde64 (runtime) · Tauri, React, React Flow, three.js (editor)

## License

GNU General Public License 3.0 (`LICENSE`). Where to find the source code, and the commit this download was built from, is in `SOURCE.txt`. The licenses of the libraries it uses are in `THIRD_PARTY_NOTICES.txt`.
