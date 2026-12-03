# CFSP simulated 假人缺陷修复报告

- **日期**：2026-12-03
- **对象**：`simPlayerImpl = simulated`（Mojang SimulatedPlayer）路径
- **基线**：`42506af`（HEAD，"fix some known bugs"），修复分支 `fix/simulated-look-and-create`，提交 `0de55bf`
- **依据**：
  - `simulated-player-static-review.md`（静态审查，2026-12-03）
  - `CFSP-simulated-test-report-2026-12-03.md`（上一轮实测报告，2026-12-03）
- **环境**：BDS 1.26.60.6 + LeviLamina 26.60.10，`D:\BedrockServer-2660-CFSP`，`simPlayerImpl = simulated`
- **构建**：`xmake build -y` 通过（clang-cl，0 error）；`sp version` 显示 Commit ID `0de55bf`（每次重建的 SHA256 会变，最后部署的是该提交的干净重建）
- **结论**：上一轮报告里最严重的 **`lookat` 俯仰角失效（假人只能水平看）已修复并实测通过**；静态审查的 #1（创建位置/维度）、#2（注视保持）一并修复；#3（关服存档）实测确认自动存档会写入 simulated 假人的 NBT，仅剩注释与文档层面需要澄清，已更新。

---

## 结论速览

| # | 问题 | 来源 | 处理 |
|---|---|---|---|
| 1 | `lookat` 俯仰角（pitch）完全不生效，放置/挖掘/交互/攻击只沿眼睛高度水平执行 | 实测报告（严重） | **已修复**，实测通过 |
| 2 | 俯视（向下）时 `build`/`destroy` 的方块射线被自身/实体命中原先截断 | 修复过程中发现 | **已修复**，实测通过 |
| 3 | `simulated` 下交互/攻击走 gametest 接口，忽略垂直朝向且无可判定结果 | 实测报告 | **已重写**，交互实测通过 |
| 4 | 非主世界创建时落在目标上方 1.62 格、创建瞬间先出现在世界出生点 | 静态审查 #1 | **已修复**，实测通过 |
| 5 | "注视保持"随旧 hook 删除而丢失 | 静态审查 #2 | **已修复**（每 tick + 每个动作前重新应用） |
| 6 | `onServerStopping` 对 simulated 的兜底假设 | 静态审查 #3 | 实测澄清：自动存档会写 NBT；注释/文档已更正 |
| 7 | simulated 专用服务器组合较新、默认实现是 protocol | 静态审查 #4 | 信息项，未改动实现 |

---

## 一、根因分析

### 1.1 `lookat` 俯仰角：BDS 丢弃 SimulatedPlayer 旋转的 pitch

用临时日志钩住 `SimulatedPlayer::tick` 观察旋转（`Vec2` 的 x = pitch，y = yaw）：

```text
# /sp p lookat SIM-t7 10 101 0   （目标略低于视线，期望 pitch≈8.6）
CFSPDBG lookat name=SIM-t7 target=(10.5,101,0.5) head=(0.5,102.52,0.5)
        before=(0,0) after=(0,-90) calc=(8.642869,-90)
```

`SimulatedPlayer::simulateLookAt(pos, LookDuration::Instant)` 只写入了 yaw，pitch 始终是 0。

```text
# /sp p lookat SIM-t7 up         （正上方，期望 pitch=-90）
CFSPDBG lookat ... target=(0.5,103.52,0.5) ... before=(0,0) after=(0,0) calc=(-90,0)
```

正上方时连 yaw 都没变（水平分量为 0），pitch 仍为 0 —— 说明 `simulateLookAt` 的 pitch 计算/写入在这版 BDS 上不生效。

直接写旋转组件可以临时生效，但会被引擎改写：

```text
（手动写 mRot=(8.64,-90) 后）
CFSPDBG tick  rot=(8.642869,-90)     <- 下一个 tick 入口还是我们写的值
CFSPDBG tick+ rot=(8.642869,-90)
（再下一次 tick 入口）
CFSPDBG tick  rot=(0,-90)            <- pitch 被改回 0，yaw 保留
```

所以"只在 `lookAt` 里调用一次 `simulateLookAt`"永远不可能保留 pitch。**必须在每个 tick、以及每个读取视线的操作之前重新写入旋转**。

### 1.2 俯视时 build/destroy 被实体命中截断

`SimPlayer::build`/`destroy` 原来调用：

```cpp
mSimPlayer->traceRay(5.25f, true, true, filter)   // includeActor = true
```

射线从头部沿视线出发。俯视时射线会先命中玩家自己的 AABB（`HitResultType::Entity`，`hit.mBlock=(0,0,0)`）：

```text
CFSPDBG destroy t=8 rot=(1.1464444,-90) hitType=1 block=(0,0,0) facing=0 destroying=0
```

这也解释了实测报告里"看向下方后 build 完全没有反应（方块不消耗）"：`hit.mType != Tile`，`useItemOn` 根本没被调用。把 `includeActor` 改为 `false` 后：

```text
CFSPDBG destroy t=1 rot=(1.1464444,-90) hitType=0 block=(1,102,0) facing=4 destroying=0
```

命中正确方块，`destroyBlock -> true`。

### 1.3 交互/攻击：gametest 接口不可用于垂直朝向

`sp p interact` 走 `simulateInteract()` 时，即使旋转已修正为俯视（`rot=(45.57,-90)`），返回值仍为 `false`（拉杆、栅栏门都不触发）；而改成自实现的"射线 + `Block::use`"后，视线以下的木门被正常打开。gametest 接口内部是否会再次改写旋转无法从外部确认，因此改为与 protocol（ghost）驱动一致的实现，行为可预期。

### 1.4 创建位置：跨维度传送偏移

`SimulatedPlayer::create` 被写死 `{0,0,0}` / 维度 0，随后 `onCreated` 里 `teleport(pos, dim)`。当 `dim != 0` 时这次传送跨维度，BDS 会把落点抬高 1.62 格（项目自己在 `SimPlayer::tp` 里已有 `-1.62` 补偿，但 `onCreated` 没有）。修复：把目标位置/维度直接交给驱动创建（`SpDriver::login` 新增 `LoginSpawn`），并给 `onCreated` 的跨维度分支补上同样的补偿（protocol 模式也受益）。

### 1.5 坐标约定（feet / eye）实测

**`create` 的 `spawnPos` 是脚底坐标，不是眼部坐标。** 在 `onCreated` 传送**之前**打点，主世界与地狱各建一个（半空/无遮挡，避免被游戏"顶出来"造成的假象）：

```text
# /sp p create pA 10 110 10 overworld
CFSPDBG create name=SIM-pA requested=(10.5,110,10.5) feet=(10.5,110,10.5) pos=(10.5,111.62001,10.5)
        head=(10.5,111.52001,10.5) aabbMin=(10.2,110,10.2) aabbMax=(10.8,111.8,10.8) dim=0 spDim=0

# /sp p create pB 100 70 100 nether
CFSPDBG create name=SIM-pB requested=(100.5,70,100.5) feet=(100.5,70,100.5) pos=(100.5,71.62001,100.5)
        head=(100.5,71.52001,100.5) aabbMin=(100.2,70,100.2) aabbMax=(100.8,71.8,100.8) dim=1 spDim=1
```

- `getFeetPos()` 与 `getAABB().min.y` 都等于请求的 Y（110 / 70）→ 身体从请求的 Y 起算，**create 传入的就是脚底**；地狱那次 `spDim=1`，说明是直接在目标维度创建，没有跨维度传送，也没有 1.62 偏移。
- 这个版本的 `Actor::getPosition()` 返回的是**眼位**（feet + 1.62，`mStateVectorComponent->mPos`），`getHeadPos()` = feet + 1.52。所以"直接拿 pos"如果指 `getPosition()`，确实拿到的是眼部坐标——但本次改动没有任何地方用 `getPosition()`：
  - 创建/传送用命令传入的脚底坐标（`/sp p create` 控制台参数、GUI 的 `getFeetPos()`、`getFeetPos()` 默认值）；
  - 列表/信息沿用原有 `getFeetPos()`；
  - 朝向用 `getHeadPos()`，与 `lookAtOffSet = pos - getHeadPos()` 的存法自洽（`reapplyLook` 用同一基准还原目标点）。
- 顺带确认 `teleport(pos, dim)` 的输入同样是脚底（主世界 Y=99、地狱 Y=70 都能对上），与 `tp()` 里"跨维度 +1.62"补偿的前提一致。

---

## 二、修改清单

| 文件 | 修改 |
|---|---|
| `src/cfsp/core/simPlayer/SpDriver.h` | `login()` 新增 `std::optional<LoginSpawn> spawn`；新增 `virtual void keepLook(ServerPlayer&, Vec3 const&)`（默认空实现，protocol 不需要） |
| `src/cfsp/core/simPlayer/SpDriverSim.cpp` | ① `login()` 用 `spawn` 直接创建到目标位置/维度；② 新增 `applyLook()`：按 `headPos → pos` 计算 `(pitch, yaw)` 并写入 `ActorRotationComponent`；③ `lookAt()` = `simulateLookAt(Instant)` + `applyLook()`；④ `keepLook()`：非移动状态下重新写入旋转；⑤ 新增 `SimulatedPlayer::tick` 钩子（`CFSPKeepLookHook`），在引擎更新之后对每个 CFSP 假人调用 `reapplyLook()`；`init()/shutdown()` 挂/卸钩子；⑥ `attack()`/`interact()` 改为基于 `traceRay` + `Player::attack` / `Block::use`（同 protocol 驱动） |
| `src/cfsp/core/simPlayer/SpDriverSim.h` | 上述声明（`init/shutdown`、`spawn` 参数、`keepLook`） |
| `src/cfsp/core/simPlayer/SpDriverGhost.{h,cpp}` | `login()` 适配新签名，忽略 `spawn`（ghost 走服务器登录流程，由 `onCreated` 传送） |
| `src/cfsp/core/simPlayer/SimPlayer.cpp` | ① `create()` 把 `pos/dim` 传给 `login()`；② `onCreated()` 跨维度时补偿 `-1.62`；③ 新增 `reapplyLook()`；④ `onServerStopping()` 注释更正（simulated 没有服务器副本兜底，但自动存档会写 NBT） |
| `src/cfsp/core/simPlayer/SimPlayer.h` | 声明 `reapplyLook()` |
| `src/cfsp/core/simPlayer/SimPlayerAction.cpp` | `attack/build/interact/use/destroy` 在执行前调用 `reapplyLook()`；`build/destroy` 的 `traceRay` 改为 `includeActor=false` |
| `CHANGELOG.md` / `CHANGELOG_ZH.md` | Unreleased/Fixed 增加条目 |

---

## 三、验证（BDS 1.26.60.6 + LeviLamina 26.60.10，`simPlayerImpl = simulated`）

测试用假人均为 `setblock`/`fill` 搭的平地，命令通过 `D:\Documents\bds-console-tool\bds.py` 发送。

### 3.1 核心回归（上一轮报告复现）

| 用例 | 命令 | 结果 |
|---|---|---|
| 看向正上方后放置 | `lookat SIM-a 10.5 102.5 10.5` → 等 5 秒 → `build 1 1` | **通过**：`testforblock 10 102 10 stone` = found（上一轮：不放置、不消耗） |
| 看向下方方块后放置 | `setblock 12 99 10 stone`；`lookat SIM-a 12.5 99.5 10.5`；`build 1 1` | **通过**：`(12,100,10)` 出现石头（命中所看方块的顶面） |
| 看向脚下方块后挖掘 | `lookat SIM-a 10.5 98.5 9.5`；`destroy 20 1 1`（钻石镐） | **通过**：`testforblock 10 98 9 air` = found（上一轮：方块不动） |
| 与视线以下的门交互 | 门在 `(11,99,10)`；`lookat SIM-a 11.5 99.5 10.5`；`interact 2 1` | **通过**：`open_bit=true` |
| 注视保持（5 秒后再动作） | 见第一行：lookat 与 build 之间 `sleep 5`，期间不发任何命令 | **通过**：仍按原目标放置 |

> 附带确认：`build`/`destroy` 现在忽略射线上的实体，视线里有生物/玩家时不会再吞掉动作。

> 以上表在提交前的构建上执行；提交 `0de55bf` 重新构建部署后又用 `Commit ID: 0de55bf` 的 DLL 复验了一次"看向正上方 + build"（`setblock 12 103 12 stone` → `lookat 12.5 102.5 12.5` → `build 1 1` → `testforblock 12 102 12 stone` 命中），结果一致。

### 3.2 创建位置/维度（静态审查 #1）

```text
/sp p create n 100 70 100 nether
/sp p info SIM-n
→ 假人坐标     : 地狱 Vec3(101.3,70,100.5)      （Y = 70，修复前为 71.62）
```

主世界对照：

```text
/sp p create a 10 99 10 overworld
→ 主世界 Vec3(10.5,99,10.5)   （Y = 99）
```

### 3.3 存档与生命周期

| 用例 | 结果 |
|---|---|
| `despawn` → `spawn` | 坐标 `(12.5,99,12.5)` 保持；物品栏 `Diamond Pickaxe(1), Stone(32)` 保持 |
| `/stop` → 重启（`autoJoin=true`） | `SIM-a` 自动上线，坐标/物品栏保持；地狱假人 `SIM-n` 也在重启后自动上线，坐标保持 |
| `save hold`（触发一次世界存档） | `data/simplayer/SIM-a/nbt` 的 md5 在 tp 前后发生变化 → **LevelStorage 存档钩子确实会写 SimulatedPlayer 的 NBT**，自动存档/`/stop` 场景不会丢最后一份存档 |

> 结论（静态审查 #3）：simulated 假人没有"服务器副本"兜底，但 `/stop`（`CFSPSaveHelperHook2`）与常规自动存档（`CFSPSaveHelperHook`）都会写入 NBT；只有强杀进程会丢最后一次存档之后的改动。原注释已更正。

### 3.4 protocol（ghost）回归

`simPlayerImpl` 临时改为 `protocol` 后：

```text
/sp p create p 10 99 10 overworld         → 坐标 (10.5,99,10.5)
/sp p lookat SIM-p 12.5 99.5 10.5
/sp p build SIM-p 1 1                     → testforblock 11 99 10 stone = found
/sp p tp SIM-p 10 99 10 overworld          → 正常
```

ghost 的登录/传送/注视/放置路径未被破坏（`login` 新签名忽略 spawn，`onCreated` 新增的补偿只在跨维度生效）。

### 3.5 其它回归

`jump`、`sneaking`、`sprinting`、`moveto`（`10.5→11.7` 朝目标移动）、`chat`、`runcmd list`、`tp`、`info`、`invinfo`、`list p`、`despawn/spawn`、`autoJoin` 均正常，服务端无新增 crash dump。

---

## 四、未能验证 / 已知限制

1. **`attack` 端到端**：本次靶场里 `summon` 返回成功但 `execute if entity @e[type=...]` / `testfor @e` 始终找不到任何实体（鸡、牛、盔甲架都试过），无法构造"低于视线的目标"来实测命中。`attack` 现在与 protocol 驱动同一实现（`traceRay` + `Player::attack`），并且使用修正后的旋转；建议用有真实客户端/可刷怪的环境补一次实测。
2. **`interact` 的命中精度**：方块交互走的是碰撞箱射线，拉杆、门这类非满方块目标需要真的"看向它"；用满方块的门验证通过，细长拉杆在角度偏一点时会落空（与协议模式一致的行为）。
3. **自动上线的时序**：首次创建后立刻重启时，地狱/未加载维度的假人有一次 autoJoin 失败（手动 `sp p spawn` 正常）。与本次改动无关，属既有行为。
4. **放置距离**：`build` 的放置目标离眼睛超过约 3 格（例如头顶 4 格以外的天花板）时 `useItemOn` 会被服务器拒绝，这一限制在修复前就存在、与朝向无关；上一轮报告复现 A 用的"头顶 4 格处放方块"实际距离眼睛只有 2.48 格，属于可放置范围。挖掘（`destroy`）的距离明显更远，不受此限。
5. `use`（使用物品）仍走 `simulateUseItem()`，物品投射方向依赖引擎；未做专门验证。

---

## 五、清理与复现

- 测试假人（`SIM-a`/`SIM-f`/`SIM-n`/`SIM-p`/`SIM-t7..t10`）已全部 `despawn` + `delete true`，`data/simplayer`、`data/group` 为空。
- 测试用平台/门/拉杆/天花板等方块已用 `fill ... air` 清理。
- `config.json` 已恢复 `simPlayerImpl = "simulated"`、`autoJoin/autoRespawn/autoDespawn = true`；服务器已 `/stop` 正常关闭。
- 复现修复前现象：`git checkout 42506af` 构建后按 `CFSP-simulated-test-report-2026-12-03.md` 的复现 A/B/C 执行，`lookat up/down` 后 `build`/`destroy`/交互都不生效；修复后按本报告 3.1 的用例执行即可对照。
- 代码复现：`git checkout fix/simulated-look-and-create` → `xmake build -y`。

## 附：关键代码位置

- `src/cfsp/core/simPlayer/SpDriverSim.cpp` — `applyLook()` / `CFSPKeepLookHook` / `SimulatedDriver::login` / `attack` / `interact` / `keepLook`
- `src/cfsp/core/simPlayer/SimPlayer.cpp` — `onCreated` 跨维度补偿、`reapplyLook()`
- `src/cfsp/core/simPlayer/SimPlayerAction.cpp` — 每个动作前的 `reapplyLook()`、`traceRay(..., false, true, ...)`
- `src/cfsp/core/simPlayer/SpDriver.h` — `LoginSpawn`、`keepLook`
