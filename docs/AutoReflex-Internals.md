# AutoReflex Internals (Design + Intent)

## Host integration

`AutoReflex.vcxproj` uses `POEFixerSdkRoot` for both the SDK headers and ImGui source files in Release and Debug builds. The default is `C:\auto_help\AUTO_POE\ExamplePlugin\POEFixer`. Update the shared ExamplePlugin checkout as a unit so its SDK and ImGui versions match the host. [POEFixer ExamplePlugin revision 84ac5cc](https://github.com/POEFixer/ExamplePlugin/tree/84ac5ccfb3f9f06c259e38c684bf5d9b834e0204)

| Release build setting | Value |
| --- | --- |
| Output | x64 Unicode DLL |
| Compiler and language | MSVC v143, C++20 |
| C++ runtime | `/MD` (`MultiThreadedDLL`) |
| Upstream preprocessor definitions | `PLUGIN_EXPORTS`, `NDEBUG`, `_WINDOWS`, `_USRDLL`, `_CRT_SECURE_NO_WARNINGS` |

`POEFIXER_PLUGIN_INFO` supplies the DLL's `AutoReflex` identity, version, SDK version, and ImGui version. POEFixer reads that metadata before calling `CreatePlugin` and then attaches the host services through `PluginSDK_AttachHost`. The host can bind a different ImGui context before each callback. `DrawSettings()` uses the settings context, and `DrawUI()` uses the overlay context for cursor-relative rules. Both callbacks skip work that requires ImGui when the host has supplied no context.

## High-level pipeline

The host calls `AutoReflexPlugin::DrawUI()` every frame while the plugin is enabled.

The plugin uses a **two-stage gate** before doing any expensive work:

1. **Cheap gates (no snapshot)** — every frame:
   - `HostCompatible()` confirms the SDK ABI is available
   - `Game.IsAttached()`, `IsInGame()`, `IsForeground()`
   - `Game.IsHostAutomationActive()` pauses AutoReflex while POEFixer is driving game input
   - `AnimationLock` has elapsed (`WaitAfterPressMs` after a keypress)
   - The overlay ImGui context is available
2. **Eval tick** — after cheap gates pass:
   - `Game.GetSnapshot(EntityType::Monster)` supplies player and area state plus the monster entities used by rules
   - `GetSnapshotBlockReason()` checks town, hideout, pause, the skill tree, and player death
   - `EvalTickCache::BeginTick()` captures the cursor and checks the player grace buff after those gates pass
   - `RuleManager::EvaluateRulesAgainstSnapshotUntilFirstFire(...)`

- At most one rule fires per evaluation tick. A rule must also satisfy its own cooldown.
- The host controls snapshot freshness through its Performance settings.
- After a rule fires, its `WaitAfterPressMs` sets the animation lock for all subsequent rule evaluation.

---

## Key files and responsibilities

- `AutoReflex.cpp` / `AutoReflex.h`
  - plugin lifecycle (`OnEnable`, `OnDisable`, `DrawUI`, `DrawSettings`)
  - cheap pre-snapshot gates, animation lock, event subscriptions
  - `OnAreaChange` → reset animation lock; `OnGameDetached` → save settings

- `core/AnimationLock.h` — post-keypress wait (`WaitAfterPressMs`)
- `core/EvalTickCache.h` — per-tick shared caches (mouse, W2S, buff reads, grace period)
- `core/ShouldExecute.cpp` — snapshot-level gates (town, pause, skill tree, dead, grace)

- `rules/RuleManager.cpp`
  - loads rules, compiles them, evaluates in `Order`
  - builds hostile/friendly candidate lists **only when enabled rules need them**
  - engages animation lock when a rule fires

- `scripting/ScriptEngine.{h,cpp}`
  - `CompiledExpression`: compile + evaluate via EXPRTK
  - DSL preprocessing via `ScriptEngineDslPreprocessor`
  - uses `EvalTickCache` for cursor distance and buff reads across rules on the same tick
- `storage/` loads and saves rules in `rules/*.json` and plugin preferences in `config/settings.json` under the plugin directory.
- `ui/SettingsPanel.cpp` edits rules and reports compilation errors. `game/KeySender.h` sends the selected virtual key when a rule fires.

---

## Rule structure and lifecycle

### `Rule` (what it means)

From `rules/Rule.h`:

- **User fields (persisted)**: `Name`, `Enabled`, `Key`, `CooldownSec`, `WaitAfterPressMs`, `Order`, `ScriptBody`
- **Runtime fields**: `CompiledExpr`, `CompileError`, `LastEvalResult`, `LastFired`, `EverFired`, `Root`

### `RuleManager::EvaluateRulesAgainstSnapshotUntilFirstFire(...)`

Hot-path structure:

1. Evaluate eligible rules in `Order`. Player rules can fire before any candidate selection runs.
2. When the first eligible monster rule is reached, build the needed candidate lists once for the tick, capped at `kMaxCandidates`.
   - `EntityType::Monster`, valid, alive, awake, inner/outer zone
   - closest subset selected by squared grid distance to the player
   - split by `Reaction` (0 hostile, 2 friendly)
3. Monster rules test candidates in the matching list. The first firing rule calls `onRuleFired`, starts its cooldown, and engages the animation lock.

Candidate vectors are `thread_local` and reused each tick to avoid allocations.

---

## ScriptEngine / CompiledExpression overview

Rules are EXPRTK double expressions (non-zero = true).

### Compile stage

- Preprocess DSL (`monsterCount` / `friendlyMonsterCount` chains) → pure EXPRTK
- Intern buff and path names for the registered rule functions.
- Keep the compiled expression and its symbols after compilation. The parser is local to the compile step.
- Compute internal needs flags at compile time to skip unused host calls during evaluation

### Evaluate stage

- Bind `PluginSDK::Entity` fields to `e_*` variables
- **Cursor distance**: via `EvalTickCache::GetOrComputeCursorDistance` (shared W2S per entity per tick)
- **Buff reads**: via `EvalTickCache::GetOrLoadBuffs` using `entity.Components.Buffs`
- Per-evaluation memoization inside `CompiledExpression` for buff/path results on one entity

### Grace period

Player grace is checked once per eval tick in `EvalTickCache::PlayerHasGracePeriod()` using `Components.EnumerateBuffs()` on the player — not on every frame.

---

## Events and lifecycle

Subscriptions use the SDK pattern from ExamplePlugin:

```cpp
auto& events = const_cast<PluginSDK::EventsService&>(ctx()->Events);
events.OnAreaChange(...);
```

Unsubscribe in `OnDisable` via stored `EventsService::Token`s.

---

## Settings / UI

- `ShowGateReason` — dev toggle showing `m_LastExecutionGateReason` (persisted in `config/settings.json`)
- Test Fire uses the selected rule's key and defaults to Q when no key is selected. It pauses while POEFixer is driving game input.
- Host SDK incompatibility banner when `HostCompatible()` is false

---

## Common pitfalls / debugging tips

- Enable **Show execution gate (dev)** to see why rules aren't running (`In town`, `Animation wait`, etc.).
- If buff checks seem wrong, create `<pluginDir>/config/enable_buffs_dump.txt` for buff debug logging.
- Keep `.nearCursor(...)` radii tight; prefer cheap filters before buff predicates.
- After area changes, animation lock resets automatically.
