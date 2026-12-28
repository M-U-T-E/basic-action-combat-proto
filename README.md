# Action Combat Prototype (Unreal Engine 5.5)

A lightweight **Unreal Engine 5.5** C++ and Blueprint action combat prototype featuring combo-based melee combat, socket-driven hitbox tracing, camera lock-on with directional strafing, stamina management, and a multi-state Behavior Tree boss AI with melee, ranged projectile, and charge attacks.

> **Repository scope:** This repo intentionally tracks only the **core C++ systems, configs, Blueprints, AI assets, animation blueprints/blendspaces, UI reticle, input setup, prototype arena map, and showcase GIF** (~10.5 MB total). Heavy third-party marketplace packs (Paragon characters, FX Variety Pack, environment packs, etc.) are excluded via [`.gitignore`](.gitignore). See [Rebuilding With Assets](#rebuilding-with-assets) below to plug assets back in.

---

## Showcase

<p align="center">
  <img src="docs/combat_demo.gif" alt="Action Combat Prototype Showcase (muted GIF)" width="720" />
</p>

_Demonstrates target lock-on with directional strafing, combo melee attacks with socket-based hitbox trace debug visualization (green = hit, red = miss), and boss AI state transitions (`Range`, `Charge`, `Melee`)._

---

## Key Features

- **Modular C++ ActorComponent architecture** — combat, stats, lock-on, weapon tracing, sprint/walk actions, projectile spawning, and boss tracking live in focused components attached to `AMainCharacter` and `ABossCharacter`.
- **Interface-driven decoupling** — `IFighter`, `IMainPlayer`, and `IEnemy` decouple combat/AI systems from concrete character Blueprints, paired with multicast delegates (`OnAttackPerformedDelegate`, `OnSprintDelegate`, `OnUpdatedTargetDelegate`).
- **Combo Melee Combat** — cycles through montage arrays with `UKismetMathLibrary::Wrap`, gated by stamina checks and reset via `AnimNotify_ResetAttack`.
- **Socket-Based Hitbox Tracing** — frame-accurate oriented box sweeps between skeletal sockets during active animation notify windows, with per-swing deduplication and optional debug draw.
- **Target Lock-On & Combat Locomotion** — sphere-sweep targeting on a custom `Fighter` trace channel, controller camera tracking, automatic break distance, dynamic spring-arm offset/lag, world-space lock-on reticle (`WBP_Lockon`), and 4-way strafe blendspace switching.
- **Stamina System With Delayed Regeneration** — health and stamina live in a `TMap<TEnumAsByte<EStat>, float>` component with retriggerable regen delay and constant-rate interpolation.
- **Multi-State Boss AI (Behavior Tree)** — switches dynamically between `Idle`, `Range`, `Charge`, and `Melee` states driven by custom C++ BT nodes and an escalating probability transition into the charge attack.
- **Enhanced Input & UE 5.5 Rendering** — configured for Enhanced Input, DX12/SM6, Lumen GI/reflections, and Virtual Shadow Maps.

---

## How It Works

### High-Level Architecture

```mermaid
flowchart LR
    subgraph Player["AMainCharacter (BP_ThirdPersonCharacter)"]
        PA["UPlayerActionsComponent"]
        PC["UCombatComponent"]
        PL["ULockonComponent"]
        PT["UTraceComponent"]
        PS["UStatsComponent"]
        PB["UBlockComponent (stub)"]
    end

    subgraph Anim["Animation Layer"]
        PAB["UPlayerAnimInstance (ABP_Player)"]
        BAB["UBossAnimInstance (ABP_Boss)"]
        TN["UToggleTraceNotifyState"]
        LN["ULookAtPlayerAnimNotifyState"]
    end

    subgraph Boss["ABossCharacter (BP_Boss)"]
        BS["UStatsComponent"]
        BC["UCombatComponent"]
        BL["ULookAtPlayerComponent"]
        BPJ["UEnemyProjectileComponent"]
        BT["BT_Boss / BB_Boss"]
        UI["WBP_Lockon WidgetComponent"]
    end

    PC -->|OnAttackPerformedDelegate| PS
    PA -->|OnSprintDelegate| PS
    PL -->|OnUpdatedTargetDelegate| PAB
    PL -->|IEnemy::OnSelect / OnDeselect| UI
    TN -->|toggles bIsAttacking| PT
    LN -->|toggles bCanRotate| BL
    PT -->|SweepMultiByChannel + TakeDamage| Boss
    BT -->|Attack / Move / Charge| Boss
    BAB -->|AnimNotify_FireProjectile| BPJ
    BPJ -->|spawns| PROJ["AEnemyProjectile (BP_Projectile)"]
    PROJ -->|TakeDamage| Player
```

---

### 1. Interfaces & Shared Data Types

| Type | Location | Purpose |
| --- | --- | --- |
| `EStat` | `Source/ActionCombat/Public/Characters/EStat.h` | Keys for the stat map: `Health`, `MaxHealth`, `Strength`, `Stamina`, `MaxStamina`, `MeleeRange` |
| `EEnemyState` | `Source/ActionCombat/Public/Characters/EEnemyState.h` | Boss AI FSM states stored in the Blackboard: `Idle`, `Range`, `Charge`, `Melee` |
| `FTraceSockets` | `Source/ActionCombat/Public/Combat/FTraceSockets.h` | Struct holding `Start`, `End`, and `Rotation` skeletal socket names for weapon sweeps |
| `IFighter` | `Source/ActionCombat/Public/Interfaces/Fighter.h` | Shared combat contract: `GetDamage()`, `Attack()`, `GetAnimDuration()`, `GetMeleeRange()` |
| `IMainPlayer` | `Source/ActionCombat/Public/Interfaces/MainPlayer.h` | Player capability check: `HasEnoughStamina(float Cost)` |
| `IEnemy` | `Source/ActionCombat/Public/Interfaces/Enemy.h` | `BlueprintImplementableEvent` hooks `OnSelect()` / `OnDeselect()` for lock-on UI feedback |

---

### 2. Player Combat & Movement Systems

`AMainCharacter` (extended in Blueprint by `BP_ThirdPersonCharacter`) composes six components:

- **`UCombatComponent`** (`ComboAttack`, `HandleResetAttack`, `RandomAttack`)
  - Checks `IMainPlayer::HasEnoughStamina(StaminaCost)` (default `5.0`) and `bCanAttack` before swinging.
  - Plays the montage at `AttackAnimations[ComboCounter]`, wraps `ComboCounter` through the array with `UKismetMathLibrary::Wrap`, and broadcasts `OnAttackPerformedDelegate(StaminaCost)`.
  - Stays locked until `AnimNotify_ResetAttack` fires `HandleResetAttack()` in `ABP_Player`.
- **`UTraceComponent`** (Socket-Driven Melee Hit Detection)
  - Active only while `bIsAttacking` is `true` (controlled by `UToggleTraceNotifyState` placed directly on attack montages).
  - Iterates through configured `FTraceSockets` entries and executes `SweepMultiByChannel` along custom trace channel **`Fighter` (`ECC_GameTraceChannel1`)** using an oriented box whose length matches the distance between `Start` and `End` sockets (`BoxCollisionLength = 30.0` default).
  - Queries `IFighter::GetDamage()` from its owner, tracks hit actors in `TargetsToIgnore` so each swing hits a target once (cleared via `HandleResetAttack()`), and applies Unreal damage via `TakeDamage()`.
  - Includes a `bDebugMode` toggle that draws green boxes on hit and red boxes on miss.
- **`ULockonComponent`** (Target Acquisition & Camera Control)
  - `ToggleLockon(float Radius = 750.0)` sweeps a sphere on `ECC_GameTraceChannel1` and locks onto the first actor implementing `UEnemy`.
  - When locked on: disables free look input, switches movement to strafing (`bOrientRotationToMovement = false`, `bUseControllerDesiredRotation = true`), adds `CameraOffsetAddition` (`0, 0, 100`) to the spring arm, slows camera lag (`20.0 -> 5.0`), invokes `IEnemy::Execute_OnSelect`, and broadcasts `OnUpdatedTargetDelegate`.
  - Every tick, rotates the controller toward the target (with a `-145` Z aim offset) and automatically disengages if distance reaches `BreakDistance` (`1200.0`).
- **`UStatsComponent`** (Health & Stamina)
  - Stores numeric attributes in `TMap<TEnumAsByte<EStat>, float>`.
  - `ReduceStamina()` flips `bCanRegen = false` and starts a `UKismetSystemLibrary::RetriggerableDelay` (`StaminaDelayDuration = 1.5s`) before `EnableRegen()` re-enables regeneration.
  - `RegenStamina()` smoothly refills stamina via `FInterpTo_Constant` at `StaminaRegenRate` (`10.0/s`).
- **`UPlayerActionsComponent`** (Sprint & Walk)
  - `Sprint()` verifies stamina against `SprintCost` (`0.1`), ignores stationary velocity, boosts `MaxWalkSpeed` to `SprintSpeed` (`600.0`), and broadcasts `OnSprintDelegate(SprintCost)`. `Walk()` restores `WalkSpeed` (`400.0`).
- **`UBlockComponent`**
  - Currently an empty scaffold component attached to `AMainCharacter` for planned blocking/parry mechanics.

---

### 3. Animation & Notify Layer

- **`UPlayerAnimInstance` (`ABP_Player`)**
  - Computes `CurrentSpeed` and directional angle `CurrentDirection` (when `bIsInCombat` is set via `HandleUpdatedTarget`), blending between `BS_PlayerMovement` (free roam) and `BS_PlayerCombatMovement` (4-way lock-on strafing).
  - Handles `AnimNotify_ResetAttack` to reset both `UCombatComponent` and `UTraceComponent`.
- **`UBossAnimInstance` (`ABP_Boss`)**
  - Tracks `CurrentSpeed` and `bIsCharging` alongside `BS_BossMovement` and boss montage/sequence states.
  - Routes `AnimNotify_StartCharge` (flips Blackboard `IsReadyToCharge`), `AnimNotify_FireProjectile` (calls `UEnemyProjectileComponent::SpawnProjectile`), and `AnimNotify_ResetAttack`.
- **`UToggleTraceNotifyState`** — sets `UTraceComponent::bIsAttacking` to `true` on `NotifyBegin` and `false` on `NotifyEnd`.
- **`ULookAtPlayerAnimNotifyState`** — toggles `ULookAtPlayerComponent::bCanRotate` during attack windows so the boss tracks the player smoothly (yaw-only `RInterpTo_Constant`, `Speed = 400.0`).

---

### 4. Boss AI State Machine

`ABossCharacter` (`BP_Boss`) initializes the `BB_Boss` Blackboard key `CurrentState` from `InitialState` on `BeginPlay()`. `PawnSensing` triggers `DetectPawn()`, transitioning the boss from `Idle` to `Range`.

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> Range : DetectPawn (player sensed)
    Range --> Melee : Distance < GetMeleeRange()
    Range --> Charge : Random > Threshold (0.9, -0.1 per cast)
    Charge --> Melee : Charge move complete + 1.0s delay
    Melee --> Range : Distance > GetMeleeRange()
```

Custom C++ Behavior Tree nodes (`Source/ActionCombat/Public/Characters/AI/`):

- **`UBTPlayerDistance`** (BT Service) — continuously computes Euclidean distance between the boss and player pawn and writes it to Blackboard key `Distance`.
- **`UBTT_RangeAttack`** (BT Task) — switches to `Melee` if inside `GetMeleeRange()`. Otherwise plays the ranged montage and rolls a random float against `Threshold` (starts at `0.9`, decreases by `0.1` each failed roll, and resets to `0.9` on success) to guarantee an eventual transition into `Charge`.
- **`UBTT_ChargeAttack`** (BT Task) — sets `BossAnim->bIsCharging = true` and waits for `IsReadyToCharge` (set by `AnimNotify_StartCharge` after the wind-up roar). Pathfinds to the player's location at `ChargeWalkSpeed` (`1400.0`, `AcceptableRadius = 150.0`), restores original walk speed on arrival, waits `1.0s`, and shifts `CurrentState` to `Melee`.
- **`UBTT_MeleeAttack`** (BT Task) — exits back to `Range` if the player leaves `GetMeleeRange()`. If between `AttackRadius` (`200.0`) and `GetMeleeRange()`, closes distance (`AcceptableRadius = 100.0`). Within `AttackRadius`, calls `IFighter::Attack()` (random montage via `UCombatComponent::RandomAttack()`) and completes once `GetAnimDuration()` elapses.

**Ranged Projectile (`UEnemyProjectileComponent` + `AEnemyProjectile`):**
- `SpawnProjectile()` locates a named scene subobject on `BP_Boss` and spawns `BP_Projectile` oriented toward the player via `FindLookAtRotation`.
- On overlap with a player-controlled pawn, `AEnemyProjectile::HandleBeginOverlap()` swaps to `HitTemplate`, stops projectile movement, disables sphere collision, deals `Damage` (`10.0`), and destroys itself after `0.5s`.

---

### 5. Input Actions (`Content/ThirdPerson/Input/`)

Uses Unreal's **Enhanced Input** plugin (`IMC_Default`):

- `IA_Move` — directional movement
- `IA_Look` — camera look (ignored while locked on)
- `IA_Jump` — jump (`Space Bar` / Gamepad bottom face button)
- `IA_Attack` — combo melee attack (`Left Mouse Button`)
- `IA_Lockon` — toggle target lock-on (`Middle Mouse Button`)
- `IA_Sprint` — hold to sprint while stamina allows (`Left Shift`)

*(Exact bindings can be viewed/edited inside `Content/ThirdPerson/Input/IMC_Default.uasset`.)*

---

## Repository Layout

```text
ActionCombat.uproject          # UE 5.5 project descriptor
docs/combat_demo.gif           # Muted gameplay showcase GIF embedded in README
Config/                        # Engine, rendering (Lumen/VSM/DX12), custom 'Fighter' trace channel, input config
Source/ActionCombat/
├── Public/ & Private/
│   ├── Animations/            # PlayerAnimInstance, BossAnimInstance, ToggleTrace & LookAtPlayer AnimNotifyStates
│   ├── Characters/            # MainCharacter, BossCharacter, StatsComponent, PlayerActionsComponent, LookAtPlayerComponent, EStat, EEnemyState
│   │   └── AI/                # BTPlayerDistance service; BTT_RangeAttack, BTT_ChargeAttack, BTT_MeleeAttack tasks
│   ├── Combat/                # CombatComponent, TraceComponent, LockonComponent, BlockComponent, EnemyProjectile*, FTraceSockets
│   └── Interfaces/            # IFighter, IMainPlayer, IEnemy
Content/
├── Animations/                # ABP_Player, ABP_Boss, BS_PlayerMovement, BS_PlayerCombatMovement, BS_BossMovement
├── Characters/                # BP_Boss, BP_Projectile, AI/ (BB_Boss, BT_Boss)
├── UI/                        # WBP_Lockon, reticle texture (26_-_lockon)
├── LevelPrototyping/          # Prototyping cube/grid meshes & materials used by the arena map
├── ThirdPerson/
│   ├── Blueprints/            # BP_ThirdPersonCharacter, BP_ThirdPersonGameMode
│   ├── Input/                 # IMC_Default + active IA_* input actions
│   └── Maps/                  # ThirdPersonMap (+ BuiltData)
└── __ExternalActors__/ & __ExternalObjects__/
```

---

## Rebuilding With Assets

Because large free Marketplace packs are excluded from Git, opening `ThirdPersonMap` out of the box will have missing references for the character meshes, animations, and projectile VFX. To restore the full playable build:

1. **Install Unreal Engine 5.5** and clone this repository.
2. Add the following free Unreal Engine / Fab assets into the project's `Content/` folder (preserving their default paths):
   - **Paragon: Greystone** (`/Game/ParagonGreystone/...`) — player skeletal mesh, locomotion animations (`Idle`, `Jog_Fwd/Bwd/Left/Right`), and combo montages (`Attack_PrimaryA/B/C_Montage`).
   - **Paragon: Grux** (`/Game/ParagonGrux/...`) — boss skeletal mesh, locomotion/charge/roar/ranged animations, and melee montages (`PrimaryAttack_LA/RA_Montage`).
   - **FX Variety Pack** (`/Game/FXVarietyPack/...`) — projectile particles (`P_ky_fireBall`, `P_ky_hit2`).
   - *(Alternatively, swap the meshes, blendspaces, montages, and Cascade particle templates directly inside `BP_ThirdPersonCharacter`, `BP_Boss`, `BP_Projectile`, `ABP_*`, `BS_*`, and `BT_Boss`.)*
3. Right-click `ActionCombat.uproject` → **Generate Visual Studio project files**.
4. Build the `ActionCombatEditor` target and open `ActionCombat.uproject` in UE 5.5.
5. Make sure any replacement character/weapon skeletons include the trace sockets configured on `UTraceComponent`, and keep the `Fighter` custom trace channel (`ECC_GameTraceChannel1`, defined in `Config/DefaultEngine.ini`) enabled for targetable actors.

---

## Known Prototype Limitations

- `UBlockComponent` is attached as a placeholder and not yet implemented.
- `UStatsComponent::ReduceHealth()` subtracts clamped damage without clamping the resulting health floor at `0`.
- `AEnemyProjectile::HandleBeginOverlap()` casts `OtherActor` to `APawn` without a null check before calling `IsPlayerControlled()`.
- `Source/ActionCombat/*/Throwaway.{h,cpp}` is an empty unused `UObject` left over from prototyping.
- No death states, hit reactions, or player/boss health HUD widgets are wired in this prototype yet.

---

## License

This project is licensed under the [MIT License](LICENSE).
