# Planter — 工作流桥接说明

这份文件给之后在本项目里工作的 Claude 会话看：记录已经搭好的工具链、怎么连上 Unreal / Blender、写代码的约定，以及搭建时踩过的坑。环境有变化时请更新这里。

最后更新：2026-11-24

## 当前进度（新会话先看这里）

工具链已全部搭好。**第一版灰模客户端（UE5_BRIDGE 的 M1–M4）已写完**，见下面“游戏：设计来源和 UE 端结构”。

| 环节 | 状态 |
|---|---|
| 灰模客户端 M1–M4 | ✅ 编译通过。回放验证过树、墙、门、`over: door` 揭示法则。2026-11-24 和真正的 `node server.js` 实时联调过：player 身份、15 Hz pose、每秒 3 格、被树挡（blocked）、顶墙（wall）、walk/push 种子、墙把人推回、`over: collapsed` 结算、R 键重开都正常。⚠️ 行走是用 `AutoWalk` 调试属性驱动的，**真人用 WASD + 鼠标还没试过**；实时走进门也没试（只在回放里验证过） |
| Claude ↔ UE 编辑器（Unreal MCP） | ✅ 2026-11-24 在 Claude 会话里实测：`search_subclasses` 查到了 `/Script/Planter.PlanterGameMode` |
| Claude ↔ Blender（Blender MCP） | ✅ 已配置并实测过 `get_scene_info`。用之前需要用户在 Blender 里点 Connect |
| C++ 编译（VS 2026 + UBT） | ✅ `PlanterEditor` 已编译成功，模块 `Planter` 已在编辑器里加载 |
| Git | ✅ `main` 分支，关键提交：`1c7b192` 初始提交，`8b256a2` 转成 C++ 项目（之后的提交看 `git log`） |

**下一步：** 美术方案（见“第四轮”）做到了第④步（哥布林和门的第一版已做，等用户看过再改），⑤地面细节（起伏、水滩、石头）的第一版也做了。五步都有了第一版；门按用户的反馈做了第二版（靠画面扭曲找门，见“门的第二版”）；之后加了腕上的终端、绊倒和涉水，游戏改成英文（见“腕上的终端”一条）；再之后是进门后的结局（“叙事和结局”）和主角的身体（“主角的身体”）。都等用户玩过再调。M4 还差“打包一次 Windows 版本”。

（2026-11-24 05:06 编辑器曾因 Smart App Control 拦截新编译的模块而起不来；用户当天自己把 SAC 关掉了，之后正常。见“搭建时踩过的坑”第一条。）

**自动联调的办法**：`node server.js` 跑起来 → `StartPIE` → 对 PIE 里的行走者 `/Game/Maps/UEDPIE_0_Forest.Forest:PersistentLevel.ForestWalker_0` 用 `set_properties` 设 `autoWalk`（`{x: 前后, y: 左右}`）和 `autoTurn`（度/秒），相当于按住按键 → 读 `forest/recordings/` 里最新的 `.jsonl`（服务器把每个 pose 记成 `player` 行，带 `blocked`/`wall` 和 `ms`）来核对。单次按键可以用 `SlateInspectorToolset.PressKey`（例如 `R`）。编辑器在后台只有 3 fps，测之前把 `/Script/UnrealEd.Default__EditorPerformanceSettings` 的 `bThrottleCPUWhenNotForeground` 临时设成 false，测完改回去。

## 游戏：设计来源和 UE 端结构

- **设计文档在仓库外**：`E:\Planter\forest\UE5_BRIDGE.md`（分工、坐标、美术、里程碑）、`E:\Planter\forest\PROTOCOL.md`（消息协议）、`E:\Planter\forest\web\client.js`（2D 参考实现，移植时逐段对照）。动手前先读。
- **原则**：心智服务器（`forest/server.js`）是唯一的真相。UE 只渲染、发玩家位置、（以后）出声音。**不在 UE 里实现或修改玩法规则**；标着“待体验”的地方先问用户。
- **坐标**：1 格 = 150 cm（`Forest::CellSize`），`UE.X = x * 150`、`UE.Y = y * 150`，不翻转；`h`（弧度）= Yaw。行走速度每秒 3 格。

| 类（`Source/Planter/`） | 职责 |
|---|---|
| `ForestTypes.h` | 协议数据结构；`FForestSpace::WallAt/Contains`（墙的碰撞数学，和 2D 版一致）；`Forest::GroundHeight(x, y)`（地面高度，全场共用）、`Forest::WaterLevel`、`Forest::OnGround` |
| `AForestGround` | 地面：跟着玩家重铺的一块起伏地形（程序化网格）、一张水面（地形低于水位的地方露出来成水滩）、散布的石头（ISM）。不参与碰撞，见“地面细节”一条 |
| `UForestLink`（GameInstanceSubsystem） | WebSocket 连接、3 秒重连、JSON 解析、按 `t` 分发成委托；`SendPose` / `SendReset` |
| `AForestTrees` | 细胞表 + ISM 实例池（512 起，不删实例只隐藏）；每实例 6 个自定义数据；生长/枯萎动画目前在 C++ 里改实例变换 |
| `AForestWall` | 驱动雾（见第二、三轮）；旧的可见墙留作调试（`bShowWall`）。地面已经搬到 `AForestGround` |
| `AForestDoor` | 黄袍白面具的哥布林牵着一扇漂浮的门，门里是卡尔科萨的天空（按视线方向实时算的，远处不发光；见“门的第二版”）。`m` 低时只是一闪一闪地出现，到 `SteadyAt` 才站定；位置漂移时哥布林走过去、门拖在绳子上；`jumpFrom` 时原地瞬间消失（门洞像眼睛一样合上），新位置的门还在晃。详见“哥布林和门”一条 |
| `AForestWalker`（APawn，不是 ACharacter） | 第一人称相机；逐行移植 `blocked()`/`move()`，不用物理碰撞；15 Hz 发 pose；viewer/回放时跟随 `player` 消息。输入是直接轮询按键（WASD/方向键上下走，鼠标/方向键左右转，结束后 R 重开），没用 Enhanced Input 资产。`UpdateWarp`：画面朝门的方位弯曲，越近越强——这是找门的方式。`BuildBody`/`UpdateBody`：主角的身体（黑西装），见“主角的身体”一条 |
| `AForestDevice` | 腕上的终端：右键抬起；圆屏上画空间的轮廓、AI 说的话、调频找门的两条波。见“腕上的终端”一条 |
| `AForestEnding` | 门后的砖房间：把行走者带进去，挂起天花板上的树和毛线，放出 Yasmine，把她最后的话送到终端。见“叙事和结局”一条 |
| `AForestYasmine` | Yasmine 的身体：从用户之前的项目移植来的、由“血肉房间”聚成的人形和头顶的眼睛 |
| `UForestEndScreen`（UUserWidget，纯 C++ 搭的） | 左上角连接状态；结算卡片，`door` 时揭示法则（文案移植自 `client.js`，现在是英文） |
| `APlanterGameMode` | 默认 Pawn = Walker；BeginPlay 时生成 Trees/Wall/Door（关卡里已有就不生成）、建结算界面、连接服务器 |

- **资产**（都是通过 MCP 建的）：`/Game/Maps/Forest`（默认地图：方向光、指定立方体贴图的天光、浓雾、一个无界后期体积把曝光固定在 EV 0 并关掉动态模糊）；`/Game/Forest/Materials/` 下 `M_ForestTree`（BaseColor 读 PerInstanceCustomData3Vector，索引 1）、`M_ForestSolid`（参数 `Color`、`Glow`，双面）、`M_ForestWall`（不受光、半透明、双面，参数 `Color`、`Opacity`）。
- **用户的第二轮方向（2026-11-24，玩过暗色方块版之后）——以这条为准，UE5_BRIDGE 第 8.4 节“墙”的两个方案作废**：
  - 2D 里成立的“看得见的墙 + 方块升降”在 3D 第一人称里不成立。**森林看起来要是无尽的**；**边界是迷雾**：越靠近边缘雾越浓，浓到什么都看不见的地方才是结界；空间越收紧，雾整体越大。
  - **树要像植物在长**（不必慢，但要有植物的直觉），不能像地形平台上下移动。树的排布要有**迷宫感**。整体往恐怖游戏靠。
  - 现在的实现：`AForestWall` 不再画墙（`bShowWall` 调试用），改为每帧驱动关卡里的 ExponentialHeightFog：密度 = `FogCalm` + `FogPressure`×pressure + `FogCollapse`×(1−tight)² + `FogEdge`×near^`FogEdgeExponent`，near 由玩家到边缘的距离和 `FogReachCells`（7 格）算出；雾色随塌缩偏暗红。雾的高度衰减被设成 0.001（默认值在眼睛高度几乎没雾）。地面铺到 400 格外。雾密度的经验换算：能见距离（米）≈ 3 / 密度。
  - `AForestTrees`：每棵树 = 1 个树干实例（引擎圆柱）+ 7 个枝杈实例（引擎圆锥，0 号是树梢）。`Shape()` 是唯一决定外形的函数：出生时细芽先抽高、再变粗、枝杈依次从贴着树干展开；随树龄长高并多出枝杈（平滑过渡，不是每代跳一下）；死亡时枝杈下垂、树干变细倾倒。形状的随机数来自格坐标，所以同一棵树形状稳定。换成 Blender 模型时保持同样的网格约定（100 cm、中心为轴心、沿 +Z）。
  - 边缘以外画了一层**纯装饰的背景树**（`Beyond*`，不在服务器里、不参与碰撞、玩家走不到），让森林在雾里没有尽头。
  - **迷宫感的排布是服务器的事**：树长在哪由 `forest/sim/life.js` 和秘密法则决定（那里现成有 `mazectric` 规则 B3/S1234）。UE 只能让一排树看起来像墙。这一点已告诉用户、等他决定，不要在 UE 里改。
  - 鼠标：引擎先把鼠标计数乘 0.07（`DefaultInput.ini` 的 AxisConfig），`MouseSensitivity` 现在是 0.7。
- **第四轮（2026-11-24，用户玩了几把新规则，“感觉还行”）——美术方向的更正，以这条为准，UE5_BRIDGE 第 8 节与之冲突的地方作废：**
  - **镜头**：参考是游戏《Bodycam》那种**挂在身上的广角摄像机**视角（文档 8.1 写得不对）。只借镜头质感，不照搬它的界面和内容。
  - **树往拟真走**，不再做像素 / PS1 风（文档 8.2 的像素化、顶点抖动、色彩量化都不做了）。用户认为现在的雾气氛围配拟真会很好。
  - **门**：整体概念参考是《黄衣之王》的卡尔科萨。原计划是**一个穿黄袍、戴白面具的哥布林牵着漂浮的门“闪现”**，不是现在这种缩放动画。
  - **方案已获批准（“都按你建议的方式走”），显卡是 RTX 5080。** 定下来的选择：不加时间码/REC 字样；树以枯瘦针叶林为主、局部混老树；每格是“一棵写实粗细的树 + 脚下一丛灌木倒木”（灌丛已做，见下面“灌丛”一条）；血缘用三种树皮表现（野生=深色带苔，人=暖色松树皮，AI=偏冷的浅色树皮且略微不对劲）；贴图用现成的 CC0，树的形状自己控制。顺序：①镜头 ②体积雾和手电 ③树皮材质→再换网格和灌丛 ④哥布林和门 ⑤地面细节。
  - **①②和③的材质部分已完成（2026-11-24）：**
    - 镜头在 `AForestWalker::UpdateCamera`：胸口高度 135 cm、视野 118°、相机用弹簧追身体朝向（会滞后和轻微过冲）、按走过的距离推进的步伐起伏、呼吸和手持漂移；暗角、色散、噪点、迟钝的自动曝光（`ExposureRange` EV −0.5…5）都设在相机自己的后期里；桶形畸变是后期材质 `M_BodycamLens`。关卡里那个后期体积不再管曝光和动态模糊。
    - 体积雾在 `AForestWall::UpdateFog`：密度仍由“能见距离”规则决定。体积雾没有自己的颜色，靠 `SetVolumetricFogEmissive(雾色 × 密度 × FogGlow)` 发光（0.15 是目测调的）。**手电在浓雾里会反成一个白球**，所以 `UpdateCamera` 里按雾的密度反比削弱光柱（`BeamStrength`、`BeamFullDensity`）。手电改回平方反比衰减（16 cd），近处过曝再被曝光拉回是想要的效果。
    - 树皮 `M_ForestBark`：三套树皮按每实例数据 1–3（人/AI/野生的份额）混合；实例数据 6、7 是这一段的粗细和长度（cm），材质用它们算 UV 重复次数，所以怎么拉伸树皮比例都不变（绕一圈的次数取整，避免接缝）。树干网格现在是圆滑带 UV 的（18 边）。地面 `M_ForestGround`。旧的 `M_ForestTree` 不再使用。
    - 贴图来自 Poly Haven（CC0）：`tree_bark_03`（野生）、`pine_bark`（人）、`bark_platanus`（AI）、`forest_leaves_02`（地面），1k。原始 jpg 在 `SourceArt/PolyHaven/`，导入后在 `/Game/Forest/Textures/`。Blender 插件里的 Poly Haven 开关是关着的，这次是用 `https://api.polyhaven.com/files/<id>` 直接下的。
    - **用户试玩后的反馈（2026-11-24）：“手电灯柱有很强的果冻效应，并且现在完全看不清场景了”。体积雾和物理手电已撤回，上面两条里关于它们的描述作废：**
      - 果冻：体积雾是多帧混合的，而灯跟着相机每帧都在动，光柱就拖在相机后面扭。看不清：平方反比衰减的灯在贴近树干时打出一个爆白圆斑，自动曝光（当时范围 EV −0.5…5）为了压它把其余画面全压黑；浓雾里灯光被雾反回来又盖住场景。
      - 现在的默认：`AForestWall::bVolumetricFog = false`（代码保留，可开）；手电回到**非平方反比**（强度 2.5、指数 2.5、锥角 14/42、半径 1900）；`ExposureRange` 收到 EV 0…0.4；暗角 0.45。镜头、畸变、树皮、地面都保留。这一组在空间中部截图确认过：灰雾里远近树影清楚、地面被照亮、没有爆白。
      - 教训：体积雾 + 物理单位的灯 + 宽范围自动曝光三样互相牵制，靠截图盲调调不稳，而且“果冻”这种随时间变化的问题截图根本看不出来。要再做光柱，先调 `r.VolumetricFog.HistoryWeight` / `GridPixelSize` / `GridSizeZ`，把灯挂到不晃的位置，并且让用户边玩边调。
    - **树冠和衰败（2026-11-24，用户：“镜头运动手感做的不错”“可以把树冠也做了”“树的衰败做的还是有点假”）：**
      - 树形改成针叶树：每棵 1 根树干 + 12 个枝位（0 号是顶梢，其余沿树干螺旋排列，下长上短、下垂上扬；冠层低处约三成是光秃的断枝）+ 每个枝位一簇针叶。全部仍由 `Shape()` 决定，现在输出到 `FShape`（每件的变换和“枯萎度”）。
      - 针叶是**两片交叉的卡片**（`BuildCards`），贴图 `T_FirBough` 是在 Blender 里把 Poly Haven 的 `fir_sapling`（CC0）正交渲染成透明底 PNG 得到的（`SourceArt/Baked/fir_card.png`；用 Eevee、纯白环境光、Standard 色彩、`film_transparent`）。原模型几十万面，没有直接进 UE。它自带的 twigs 贴图是单根针叶的拼图，不能当卡片用。材质 `M_ForestNeedles`（遮罩、双面）。
      - **衰败不再缩放、不再倾倒**（那是“假”的来源）。现在分三段：针叶变褐、下垂、掉落并变稀；枝条从梢部往回被蚀掉；最后树干从顶部往下被蚀掉，边缘发黑。蚀掉是 `M_ForestBark` 里的遮罩做的：每件实例数据 5 = 枯萎度（0 活着…1 没了），阈值沿这一段的长度推进，并用树皮亮度当噪声，所以是成片烂掉而不是一条齐线。`WitherSeconds` = 10。
      - 做材质遮罩时踩的坑：阈值的起点必须高于“长度 + 噪声”的最大值，否则活着的浅色树皮顶端会被误裁（第一次把 2.0 写成了 1.4）。
      - 在 Blender 里做完要把临时场景和带进来的数据块删干净（用户的文件是 `E:\blender\Plenter_assets.blend`，不要改动、不要保存）。
      - 没验证：生长和衰败是随时间变化的，截图看不出来，只确认了活着的树完整、树冠的针叶剪影正确。
    - **灌丛（2026-11-24，用户：“先补灌丛”）：**
      - 每棵树脚下一圈下层植被，树干因此收细到 `TrunkWidthCells` 0.58（原来靠粗树干填满整格）。`AForestTrees::Brush` 是一个 `FForestBrush` 数组（`Mesh`、`SizeCells`、`Stretch` 竖向拉伸、`Lean` 斜靠角度、`Reach` 离树心多远、`Chance` 出现概率），每项一个 ISM（`BrushInstances`），由 `Shape()` 里的灌丛段按格坐标随机决定有没有、朝哪、多大。默认 8 项：3 种枯枝（斜靠在树干上）、3 种灌木（竖向拉高 2 倍左右，挡住视线下半）、2 种蕨。
      - 资产来自 Poly Haven（CC0）：`dry_branches_medium_01`、`fern_02`、`wild_rooibos_bush`。**UE 的 `import_file` 不收 glTF**（只收 fbx/obj），所以在 Blender 里开临时场景把 glTF 转成 FBX 再导（转完删干净，不保存用户的文件）。导入时 `combine_meshes` 关掉，每个变体是单独的网格：`/Game/Forest/Meshes/{Branches,Bush,Fern}/SM_<Kind>_<id>_<字母>`。贴图 `T_{Branches,Fern,Bush}_{D,N,ARM}`、`T_{Fern,Bush}_A`；材质 `M_ForestBrush_{Branches,Fern,Bush}`（遮罩、双面、勾了 ISM，实例数据 0 = 枯萎度，标量参数 `Brightness` ← `BrushBrightness` 0.5）。
      - **导进来的网格只有约 1 个单位大、轴心也不在脚下**，所以代码不信任网格的原点和尺寸：BeginPlay 记下每个网格的包围盒（`BrushOrigins`/`BrushExtents`），摆放时按包围盒算缩放（`SizeCells × 150 / 原始宽度`）并把包围盒底面中心对到地面。以后换别的灌木模型不用管它的单位和轴心。
      - **尺寸上限：灌丛必须收在本格之内（离树心约 0.6 格以内）。** 第一版放大了，探进了旁边可走的格子，相机会从枝条里穿过去。
      - 灌丛在生长的前 22% 就升起来（新生的树从出生起就挡路，细芽阶段格子看起来是空的，灌丛先把格子占住）；衰败到后半段（`Decay` 0.5–1）才蚀掉。ISM 的裁剪距离 2600 cm（雾最远只让看 12 格 = 1800 cm）。
      - 截图确认过（林子中部和边缘各几张）：灌丛围在树脚、树间的路是通的、手电照亮近处的枝叶。没验证：灌丛升起和蚀掉的过程、帧率（每棵树多了最多 8 个实例）、真人贴着树走时会不会还有枝条穿镜头。
      - 抓图的可靠办法：`CaptureEditorImage` 的结果小的时候是内联返回的，看不了；改用 Win32 的 `PrintWindow` 直接抓 UnrealEditor 窗口再裁到视口（脚本在会话的临时目录里，没进仓库，要用时重写：`GetWindowRect` + `PrintWindow(h, dc, 2)`，裁掉上 9.8%、右 20.5%）。相机俯仰不能通过 MCP 设 `controlRotation`，用行走者的 `mountPitch` 代替。
    - **哥布林和门（2026-11-24，用户：“做哥布林和门”）——第一版，用户还没看过：**
      - **构成**（`AForestDoor`，组件：`Hang`→`Door`、`Stand`→`Keeper`+`Grip`→`Rope`、`SkyLight`）：服务器的 `(x, y)` 是门洞正下方的地面。门（`SM_CarcosaDoor`，从墙里扯下来的旧木门框，底下还挂着断茬和根）悬在 `FloatHeight` 38 cm 处，缓慢起伏、像钟摆一样晃。哥布林（`SM_Goblin`，125 cm，驼背、兜帽、长耳、一只手垂着很长的手指）站在门旁 `KeeperOffset`，举着的那只手牵绳，绳子系在门柱的铁环上。整组始终转向玩家。
      - **门里的天空就是穿雾的信号**：`M_CarcosaSky` 是不受光、半透明、**关掉了雾**（`bUseTranslucencyVertexFog = false`）的材质，贴图 `T_CarcosaSky` 是在 Blender 里用 numpy 画的（`SourceArt/Baked/carcosa_sky.png`：病黄的天、沉入哈利湖的双日、塔、**在塔前面的月亮**、黑星）。所以远处雾里能看到一小块竖着的黄光，被树干遮挡时会断续。这取代了 UE5_BRIDGE 8.6 的“黑洞扭曲”。`SkyBrightness` 0.5（1.4 时整块爆成一片黄，什么都看不出）。门前还有一盏随 `m` 变亮的暖黄点光（`SkyLight`）。
      - **`m` 的表现**（不做平滑淡入，也不缩放）：`m < SteadyAt`（0.35）时只是**一闪**——时间切成 `GlimpseEvery`（1.4 秒）一段，每段最多出现一次，`m` 越大出现得越多、越久（`GlimpseSeconds` 0.07–1.1 秒）；到 0.35 以上就一直站在那里（服务器 0.5 起可以走进去、0.3 起哥布林会逃）。
      - **漂移（小恶魔引诱）**：Actor 以 `WalkCellsPerSecond` 1.15 匀速走向目标（服务器是 0.9 格/秒）；哥布林有碎步起伏、左右摇、朝行进方向倾，同时脸一直对着玩家；门的顶部向后拖（`TrailPerSpeed`）。
      - **瞬移**：新位置直接出现，`Arrive()` 给门一个摆动初速（`ArrivalSwing`），由弹簧阻尼（`SwingStiffness`/`SwingDamping`）慢慢停下，绳子跟着晃。旧位置生成一个“残影”Actor：哥布林的身形只留 `AfterimageSeconds`（0.09 秒），门在 `GhostSeconds`（0.4 秒）里先收窄成一条竖线、再缩短到没有。只有瞬移那一刻它正被看见（`bSeen`）才留残影。
      - 绳子是引擎的 `UCableComponent`（**加了 `CableComponent` 插件和模块依赖**），`bResetAfterTeleport` 打开，所以瞬移时绳子不会横跨地图抽一下。
      - 材质：袍子 `M_GoblinCloth`（参数 `Color`，用地面贴图当污渍）、木头 `M_DoorWood`（借用野生树皮贴图，参数 `Brightness`）、面具/皮肤/眼洞/铁环/绳子用 `M_ForestSolid`。颜色都是 `AForestDoor` 上的属性，在 `Dress()` 里按材质槽名（`CT_Robe`、`CT_Mask`、`CT_Skin`、`CT_Void`、`CT_Wood`、`CT_Sky`、`CT_Iron`）套上去。
      - 模型是在 Blender 里用脚本搭的（没有用生成器）。可编辑的源文件 `SourceArt/Goblin/goblin_door.blend`，导出的 `SM_Goblin.fbx`、`SM_CarcosaDoor.fbx` 在旁边。哥布林的网格举的是 +Y 那只手，组件用 Y 缩放 −1 镜像，让举手的一侧朝向门。
      - **怎么测**（门只在玩家“不可预测”时才出现，自动行走触发不了）：`Tools/make-door-fixture.mjs <某个录制> <输出.jsonl>` 生成一段假录制——观看者站着不动，门在他面前依次闪现（2–10 秒）、站定、被牵着走过去再回来（15.5–26 秒）、瞬移两次（29.5 秒和 38 秒）。然后 `node server.js --replay <输出> --port 8792`，把 `/Script/Planter.Default__PlanterGameMode` 的 `serverUrl` 设成 `ws://127.0.0.1:8792/ws?role=viewer`，`StartPIE`，隔一秒多抓一张图拼成总览。
      - 这样验证过的：站定时的样子、牵着走时门的倾斜和哥布林的位置、瞬移后的残影竖线和新位置的摆动、绳子连在手和铁环之间、天空在 0.5 亮度下能看清。闪现阶段也拍到了（连拍：`m` 很低时基本看不到，站定前约 1.5 秒出现一次 0.6 秒左右的闪现、消失、然后站定；更早那些不到 0.1 秒的闪现连拍抓不到）；袍子调暗（脏芥末色）和木头调暗后的样子也看过。用户自己和真服务器玩过一局并走进了门（日志 15:25 `over: door at gen 96 after 105 s`），所以**实时走进门是通的**。**没验证的**：所有随时间的手感（步伐、摆动的快慢、闪现的节奏）、从很远的雾里看那块黄光有多显眼。用户对这一版的看法还没听到。哥布林旁边如果正好有树，会和树穿插（服务器只保证门那一格和上面一格不长树）。
      - 注意：不要用 Kevin Ross 的“黄印”图形（见下）。现在的设计里没有任何符号。
    - **门的第二版（2026-11-24，用户玩过第一版之后）——以这条为准，上面“哥布林和门”里“门里的天空就是穿雾的信号”那一条作废：**
      - 用户的原话要点：门的贴图“很远就能看见”，玩家看到就往那里跑，引导有问题；“卡尔科萨的画面太像一幅画了，看起来并不像一个里世界”；想要的是**黄衣和门所在的方位在玩家视角里有黑洞扭曲空间的感觉，离得越近扭曲越严重**。（第一版把天空做成不受雾影响当信号，是我的判断错了：能从远处看见的东西就是灯塔。）
      - **找门靠“感到”，不靠“看见”**：`AForestWalker::UpdateWarp` 每帧算出门在画面里的位置和距离，驱动后期材质 `M_DoorWarp`（参数 `Center`、`Strength`、`Aspect`）。强度 = 门的显现程度（`AForestDoor::GetPull()`，`m` 到 `PullFullAt` 0.5 为满）× 距离项：`WarpFarCells`（14 格）以外为零，`WarpNearCells`（1.2 格）以内最强，中间按 `WarpCurve`（1.7）走，所以大半程很弱、最后几格陡升。门不在视野里时，中心被夹在画面对应一侧的边缘外一点，扭曲从那一侧渗进来。强度有缓动（`WarpEaseSpeed`），位置没有（瞬移就是瞬移）。`WarpStrength` 是总开关。
      - `M_DoorWarp` 是后期材质（`BL_SceneColorAfterTonemapping`，优先级 −1，排在桶形畸变之前），核心是三个 Custom（HLSL）节点，各算一个颜色通道的采样位置（略有色散）。形状：位移在中心为零、在半径 `r0` 处最大（`g = x·e^(1−x)`），所以**门本身不被揉碎，被拉弯的是它周围的世界**；另有少量旋转、向外传的细波纹和缓慢的脉动；靠近画面边缘时位移归零（否则采样出界会拉出条纹）。第一稿用的是真正的引力透镜公式（中心黑、爱因斯坦环），两格外门就变成一只巨大的眼球，完全认不出门；第二稿旋转 0.55 弧度，整个画面转了三十度。现在的系数是：拉 0.034、转 0.15、色散 1/1.027/1.054。
      - **门洞是洞不是画**：`M_CarcosaSky` 现在是不透明、不受光、**受雾**的材质，没有贴图，一个 Custom 节点按**视线的世界方向**算出那个世界：病黄的天、流动的云、沉在湖面的双日（世界 +X 方向）、两排塔、塔前面的月亮（约 +132° 方向）、闪烁的黑星、地平线下的湖面倒影和水纹。因为只看方向，门框摇晃时里面不动，走近是从门框边露出更多而不是画变大，绕到门的另一侧看到的是那个世界的另一个方向。旧贴图 `T_CarcosaSky` 还在但没人用了。颜色是线性值直接写的，第一稿整体过曝成一块白板（看起来像材质没挂上，其实是太亮 + 泛光）。
      - **远处不发光**：`AForestDoor::GlowCells`（4, 9）——9 格外门洞和门前的灯完全不亮，4 格内全亮。只靠雾不够：发光的门洞在 18 格外仍是一块看得见的白板。现在远处的门只是雾里一块和树干差不多的暗影。扭曲（14 格）比光（9 格）先到：先感到，快到跟前才看见。
      - **怎么测**：`Tools/make-warp-fixture.mjs <某个录制> <输出.jsonl>`：门完全显现、立在 18 格外不动，观看者走到 14/10/7/4/2 格各停一下，再转 90°、180° 背对它、转回来（脚本打印每一步的时间）。同门的测法（8792、viewer、后台连拍）。停在最后一步时回放已结束、镜头不动，可以直接改材质里 Custom 节点的 `code` 再 `recompile`，画面立刻更新，不用重启 PIE；把行走者的 `warpStrength` 设 0 可以看没有扭曲的门。
      - 这样验证过的：18/14/10 格时门是暗的、不显眼；7 格开始亮；4 格地面明显朝门弯；2 格时世界绕着门拧但门、哥布林、门里的塔和太阳都认得出；门洞里的画面正确。**没验证的**：一切随时间的东西——脉动和波纹动起来是否舒服、会不会晕、远处那点微弱的扭曲到底能不能被注意到、转身时边缘渗进来的扭曲够不够明显（静止截图里几乎看不出）、门框摇晃时“里面不动”的效果。强弱是我按截图定的，要用户玩了再调。测试用的是清掉树的开阔地，真实森林里树会挡住门的暗影。
      - **用 MCP 建 Custom 节点**：`add_expression` 类名 `MaterialExpressionCustom`；`code` 和 `outputType`（`CMOT_Float3` 等）直接 `set_properties`；`inputs` 不能一步设成多个改了名的元素（报 “ArrayAdd: elements changed alongside the size change”），要先读出现有的那一个、每次原样追加一个把数组撑到够长，最后再统一改 `inputName`，然后就能用 `connect_expressions` 按名字接线。代码里可以用 `struct F { … }; F f;` 的写法定义辅助函数。`save_assets` 在 PIE 运行时会报 “Asset does not exist”，停了 PIE 再存。
    - **腕上的终端、绊倒和涉水、英文（2026-11-24，用户的方案确认：“手持终端可以用鼠标右键调用；绊倒和涉水按你说的做；语音先不做（屏幕上文字），整个游戏按先英文做”）：**
      - **终端 `AForestDevice`**：行走者 BeginPlay 时生成并挂在相机上，**不自己 Tick**，由 `AForestWalker::DriveDevice` 每帧在相机更新之后驱动（`Drive(是否抬起, 旋钮转了几格, dt)`）。**按住鼠标右键抬起**，松开放下；滚轮一格一格转旋钮，Q/E 连续转。模型 `SM_WristDevice`（Blender 脚本搭的，源文件 `SourceArt/Device/`；只有袖子、手套拳头和仪器，没有手指）。网格约定：前臂沿 +X（手在 +X 端），屏幕朝 +Z；抬起/放下的姿势用“前臂方向 + 屏幕朝向”两个向量给（`RaisedAlong`/`RaisedFacing`，相机空间），比旋转角好调。它离手电只有一掌远，所以**不投影**（否则半个森林都黑了）。
      - **屏幕**是一张 `UCanvasRenderTarget2D`（512²，`RTF_RGBA8_SRGB`，抬起时每秒重画 30 次），在 `AForestDevice::Paint` 里用线和字画出来，再经 `M_DeviceScreen`（不受光；两个 Custom 节点：一个把画面弯成球面，一个加扫描线、滚动亮带、闪烁、边缘压暗；贴图参数 `Screen`、标量 `Brightness`）显示。屏上三样东西：
        - **轮廓**：服务器 `space` 的 64 个半径，以行走者为中心、面朝上画成一圈；两个刻度环是 8 格和 16 格，屏边是 `RangeCells` 22 格。**故意不准**：一个点一个点地重新测量，`SweepSeconds` 2.4 秒才扫完一圈，每个点带 `TraceNoiseCells` 的误差；空间快塌时线变红。
        - **字**：AI 每种下一句话（`plant` 且 `who: ai` 的 `text`）就逐字打出来，解救的句子用琥珀色并插队。说话时屏幕闪一下光（手臂放下时余光也能看到）。顶上一行小字是 AI 的状态（`mind.mode` → LISTENING / IT IS THINKING / IT IS PLANTING / IT IS COMING FOR YOU / IT HOLDS THE WALL）——这一行不是用户要求的，是我顺手加的，不要可以删。
        - **两条波**：绿的是旋钮（`Dial` 0…1），琥珀的是门发出的“音”（`Note`）。转旋钮让两条波重合（`Bandwidth` 0.045 以内算调准）；调准后底下一排刻度亮起的格数 = 门的显现程度 × 调准程度 × **天线增益**（面朝门时最大，`Beam` 3 → 偏 37° 剩一半）。所以是转身找方向，**只给方向不给距离**。门每瞬移一次、或从无到有，`Note` 就换一个值，要重调。没有门时琥珀波只是噪声。调准时指示灯亮、屏上出现 HELD。
      - 和画面扭曲的分工：终端管远处（任何距离都能测方向，但要抬手、调频、转身）；扭曲管最后 14 格（被动）。**调频必须能边走边做**：站着不动门会消退（服务器的“不可预测度”会掉）。
      - **绊倒和涉水只在 UE 里**（服务器不知道地面）：`AForestWalker::PaceNow()` 给出速度倍率，`FeelStones()` 在每次移动后查周围 9 格的石头（`AForestGround::StonesIn`，和撒石头用的是同一个函数，所以踩到的就是看到的那块）。20 cm 以上的石头“刚踩上”的那一下有 `TripChance` 20% 绊倒：`TripSeconds` 0.55 秒内速度从 30% 回到 100%，镜头前栽、侧倾、下沉；之后 `TripRestSeconds` 2.5 秒内不会再绊。水深 2 cm 起减速，12 cm 起减到 `WadeSpeed` 75%，镜头起伏变沉。**底线：任何时候都不能让一秒内的位移低于 0.5 格**——服务器（`sim/law.js`）会把那一秒当成“站住”，而站住会让墙收紧、门消退。`sim/body.js` 的“在走”阈值是每秒 0.4 格。
      - **英文**：`APlanterGameMode::Language`（默认 `en`）→ `UForestLink::SetLanguage` → 以 player 身份加入实时服务器时发 `{"t":"config","lang":"en"}`，AI 的句子就是英文的。结算界面和状态文字全部改成了英文。**终端上的字用的是引擎自带字体，没有中文字形**；要切回中文得先换字体。服务器自己的默认仍是 zh（2D 网页端不受影响，除非 UE 连上去改了它）。
      - **怎么测**：`Tools/make-device-fixture.mjs`（观看者站在一个不规则、慢慢收紧的空间里，门在正前方 8 格；AI 说三句话，其中一句是解救；观看者原地转一整圈；门瞬移一次）。回放时把行走者的 `bAutoRaise` 设成 true；终端在 PIE 里是 `…PersistentLevel.ForestDevice_0`，读它的 `note`、把 `dial` 设成同样的值就调准了。绊倒和涉水要以 player 身份走，**另开一个测试服务器**（`node server.js --port 8793`，再用 node 连上去发 `{"t":"config","llm":false}` 关掉语言模型免得花钱），不要用用户的 8791。
      - 这样验证过的：终端抬起后的位置和朝向、屏幕三样东西都画对了、没调准时两条波不同频且刻度暗、调准并面朝门时两波重合刻度全亮指示灯亮、解救的句子是琥珀色；踩上一块 47 cm 的石头速度从 3.0 掉到约 1.05 格/秒、半秒恢复、没有任何一秒被判成站住。**没验证的**：真人右键抬手和滚轮调频的手感（我用调试属性驱动的）、抬手放手的动画过程、绊倒时镜头的观感、涉水减速（测试路线只蹭到 6 cm 深的水，按当时的参数只减 3%，之后把起效深度从 4–20 cm 改成了 2–12 cm，改完没再测）、和真服务器一起跑时英文句子的实际长度会不会超出三行。绊倒的频率：自由行走约 20 秒才踩到一块够大的石头，按 20% 算大约一两分钟绊一次，可能偏少。
      - 已知的毛病：拳头是一个大圆球，像拳击手套；没有声音（调频、绊倒、涉水都没有）；终端上没有任何刻度文字说明，第一次用的人不知道滚轮是干什么的。
      - 用 MCP 关编辑器时如果弹出 “Save Content” 对话框，MCP 调用会超时（编辑器被模态框卡住）。往对话框窗口 `PostMessage` 一个回车（`WM_KEYDOWN`/`WM_KEYUP` `VK_RETURN`）等于点 “Save Selected”；模拟鼠标点击的消息对 Slate 不起作用。更好的办法是关之前先停 PIE 再 `save_assets`（PIE 运行时 `save_assets` 会失败）。
    - **叙事和结局（2026-11-24）——用户写的概念文字和对结局的要求，以这条为准：**
      - 用户的概念文字原文存在服务器的 `forest/sim/llm.js`（常量 `BACKGROUND`）里，结局时原样交给模型。要点：主角迷惘在雾林里，被“黄色的印记”引到这里，忘了自己为何而来；**主角是 Yasmine 的造物主**；Yasmine 说“我们都是一团纠缠的线团”“线团里的线也不能融于一体”；主角永远带着工具（终端），从里面看到 Yasmine 的思绪；门是通往 Carcosa 的间隙；跨进去之后“褪去一切，一切都将变得不再重要”。
      - **Yasmine 没有“希望”这个概念**（用户明确说的）：她的期望只是对主角主动动作的回应和对世界的干涉（播种），她只是希望主角尽量不要被密林困住。这写进了提示词开头的 `WHO`（觅食和结局共用，所以她从第一句到最后一句是同一个声音）。之前她的提示词里没有名字、不知道主角是谁。
      - **结局**：走进门之后不再出结算卡片（`UForestEndScreen` 对 `door` 不显示；法则揭示因此暂时没有地方看，数据还在 `over.law` 里），而是 `AForestEnding` 把行走者带进一间**砖砌的房间**，里面只有主角和 Yasmine：
        - 房间在森林正上方 400 米（`Altitude`），所以什么都不用卸载。六个面是程序化网格，UV 按米算，贴 Poly Haven 的 `red_brick_03`（CC0，`M_EndingBrick`）。一盏光秃秃的灯泡。进房间后雾被关掉（`AForestWall::SetStill`），行走者进入“房间模式”（`AForestWalker::EnterRoom`：慢走、四面墙夹住、不再发 pose；按 R 仍然重开，新森林的 snapshot 会把人放回地面）。
        - **天花板**：`AForestTrees::Hang` 把走进门那一刻还活着的每棵树缩小、翻过来挂在天花板上，位置和森林里一一对应（整片空间刚好铺满天花板，比例自动算）；`AForestEnding::LayYarn` 沿着主角整场走过的路（`AForestWalker::GetTrail`，每半格记一个点）拉一根下垂的毛线。用户说这部分“做完以后可以再调”。
        - **Yasmine 的身体 `AForestYasmine`**：用户之前的项目 `F:\ANTs`（“Night, 8looming Jasmine”）里**没有三维模型文件**，她的身体在那边是代码生成的：一副骨架、按“身体长出来的顺序”分布在骨头上的一组点、每个点上一个带血管的“血肉房间”，头顶一只眼睛（`web/human.js`、`web/bodymodel.js`、`app/src/shaders/flesh.js`、`eye.js`）。这里是把那套定义原样移植过来（骨架比例、分区、点的排布、手臂的缓慢摆动、房间的漂移都是原来的数），不是另做了一个模型。房间数 = 40 + 3 × 她这一局长出的概念数（`mind.nodes`，一局长走下来大约 90 → 310 个房间；原作里 40 个是瘦的、300 个是饱满的）。她始终转向主角，眼睛看着主角，进房间后用 7 秒从核心到四肢一个个房间聚起来。材质 `M_YasmineFlesh`（Custom 节点：肉色、血管、沿血管搏动的血，移植自原着色器的颜色部分）和 `M_YasmineEye`（巩膜、虹膜纤维、瞳孔、眼睑）。原作里只有她“状态好”时房间才聚成人形；这里她总是人形，因为这是相见。
        - **她的话**：服务器在 `over`（`door`）之后调一次语言模型（`sim/llm.js` 的 `epilogue`：给它她的身份、房间里的情形、用户的概念文字原文、这一局的统计和她最后说过的几句话，要求只用给出的事实、不许诺不希望），几秒后发一条新消息 `epilogue`（协议里加了这一行，也挂在 `over.epilogue` 上给后来的客户端）。没配密钥或模型失败时用统计数字拼几句。UE 收到后等她聚完（`SpeakAfter` 6 秒）把每句话送进终端（`AForestDevice::Say`），主角抬手看。
      - **主角穿黑西装**（用户：有点像《双峰》里的 Dale Cooper）：终端那只手臂的袖子是黑的；整个人的模型后来也做了，见下面“主角的身体”一条。只借“黑西装”这个造型，不要做成那个角色或演员的样子。
      - **怎么测**：`Tools/make-ending-fixture.mjs`（一段 12 秒的乱走，然后 `over: door`，再过 3.5 秒 `epilogue`）。回放里观看者也能在房间里走动。
      - 这样验证过的：进门后房间、灯、天花板上的树和毛线、Yasmine 聚成人形和眼睛、终端上出现她的话、黑袖子，都在回放里截图看过；服务器的 `epilogue` 用假数据跑过（走的是没有密钥的那条路）。**没验证的**：真的走进门触发这一切（只在回放里触发过）；**真正调用 DeepSeek 生成的那段话没跑过**，不知道它写得怎么样、会不会超出终端的三行；她聚起来的过程和摆动；从房间按 R 回到森林。Yasmine 的房间大小试了三次（0.5 像一串珠子，0.82 糊成一堆，现在 `RoomScale` 0.64）。
    - **主角的身体（2026-11-24，用户：“做整个人”）——第一版，用户还没看过：**
      - **构成**：黑西装、白衬衫、深色领带、黑手套、黑皮鞋的男人，六种网格（`/Game/Forest/Body/SM_Body_{Torso,Head,UpperArm,Forearm,Thigh,Shin}`，Blender 脚本搭的，源文件 `SourceArt/Body/walker_body.blend` 和旁边的 fbx）。**没有骨骼**：每一段是一个硬的静态网格，轴心在关节上（躯干在脚下地面、头在颈根、上臂在肩、前臂在肘、大腿在髋、小腿在膝），手臂和腿只建了一侧，另一侧是组件 Y 缩放 −1 的镜像。所有材质槽都是 `M_ForestSolid`，颜色在 `AForestWalker::BuildBody` 里按槽名（`CT_Suit`、`CT_Shirt`、`CT_Tie`、`CT_Glove`、`CT_Shoe`、`CT_Skin`、`CT_Hair`）套上去。
      - **挂在行走者上**：`BuildBody()`（BeginPlay）建组件，`UpdateBody()` 每帧在相机更新之后摆姿势。身体朝向是行走者想去的方向（不是那台有弹簧的相机），整体在相机柱子后面 `BodyOffset`（−22 cm：外套前襟在镜头后面约 5 cm，镜头像是别在胸口上）。**头对自己不可见**（`SetOwnerNoSee`，否则抬头时满屏都是后脑勺），但仍然投影（`bCastHiddenShadow`）。左臂在终端抬起时隐藏（那时画面里的手臂是终端自己的）。
      - **动作全是算出来的**，用的是晃镜头的同一个 `StepPhase`/`StepAmount`：大腿前后摆 `Gait.X`（24°）、腿往前迈时屈膝 `Gait.Y`（36°）、手臂反向摆 `Gait.Z`（20°）；森林里的速度（每秒 3 格其实是跑）下肘部弯起 `ArmBend`（40°），慢走（结局房间）时手臂垂着。**`ArmBend` 决定镜头里看得到多少手臂**：40 时平视只有手套尖在每一步的最高点擦到画面底边；60 时拳头会明显摆进画面。用户说过喜欢现在的镜头手感，所以默认取了几乎看不到的那一档。
      - **胸口的相机看不到多少自己**（这是真的：镜头就在胸口上，身体在它后面和下面）：平视时基本看不到；低头 30° 以上能看到交替摆上来的黑袖子、白袖口、黑手套；低头接近垂直能看到鞋尖。森林里主光源是胸口的手电，照不出自己的影子；结局房间里灯泡会把整个人的影子打在地上和墙上（包括头）。
      - **怎么看整个人**：PIE 里把行走者的 `bodyOffset` 设成 `{x: 190}`，身体就站到镜头前面两米（背对镜头），配合 `mountPitch` −14。**`mountPitch` 设在 CDO 上不管用**（生成出来的行走者还是 −3），要对 PIE 里的实例设。
      - 这样验证过的：从背后看整个人（西装、袖口、手套、裤腿、鞋）、站立和慢走、头的影子在墙上、跑动时低头看到的手臂、平视时手套尖偶尔擦到底边。**没验证的**：正面（脸、领带、翻领只在 Blender 里看过）；跑动时腿的动作（只从正上方看到鞋尖，没从外面看过全速的步态）；绊倒时身体不跟着栽（只有镜头栽）；真人低头看的观感；终端抬起时左臂隐藏的那一下。
      - 已知的毛病：像个木头人——关节是球，肩膀很方，手套是一片扁的“连指手套”；脸只有鼻子、耳朵、下巴的大形；转身时身体是瞬间跟着转的。要更像人得换成带骨骼的模型和真正的动画。
      - Blender 里拆肘关节的办法：复制网格、按高度删掉另一半、`holes_fill` 封口、在关节处加一个球（弯起来不露缝）、把前臂的顶点整体平移让原点落在肘上。
    - **引导、读完再走、手臂、天花板的雾（2026-11-24 晚，用户玩过“整个人”之后）——以这条为准，上面“主角的身体”“腕上的终端”“叙事和结局”里与之冲突的地方作废：**
      - 用户的原话要点：上半身太僵，“至少需要手臂行为自然”；想要交互：“前面碰到树了就有几率去扶上去”“踉跄的时候可以自然摆动”；**最主要的是没有引导**——开局要有一个强制举起终端的动画（比右键举起更近），把文字引导看完，“看完了以后游戏再开始运行”；进房间时同样先把总结读完再自由活动；bug：进房间后空间扭曲和调频的方向还在；天花板的林子上加一点“模拟最后的雾”，不要太厚，要能看见黄线。
      - **终端的阅读模式**（`AForestDevice::Read(标题, 页)` / `IsReading()` / `TurnPage()` / `StopReading()`）：有东西要读时终端被强制举到 `ReadLocation`（13.5 cm，比右键的 17.5 更近、更正对镜头），屏上只显示这一页（字比平时大：`ReadScale` 1.75、每行 `ReadLetters` 20 个字母、一页最多约 9 行；页里的换行保留，空行留空），逐字打出，底下是页码和闪烁的 CLICK。**左键 / 空格 / 回车**翻页：第一下把没打完的字补全，再一下翻页，最后一页翻过去终端放下。读的时候脚不能动（`AForestWalker::Reading`），可以转头。测试用 `autoRead`（秒）自动翻页。
      - **开局引导**：`AForestWalker::Briefing`（7 页英文，可在属性里改；`bBrief` 关掉）。每次启动游戏只在第一片森林前出现一次（`UForestLink::IsBriefed`，重开不再出现），只在实时的 player 身份下出现（回放里没有）。**读的时候服务器是停的**：协议里加了 `hold`（`UForestLink::SendHold`；见 `forest/PROTOCOL.md`）。放开时如果这一局还没开始过，服务器用同一个种子重开并重发 snapshot（森林一样、所有计时归零），所以读多久都不算“站着不动”。
      - **结局**：进房间后行走者被按住（`SetHeld`），Yasmine 聚起来（`SpeakAfter` 6 秒），然后终端举起、她的话分页读完（`AForestEnding::Speak` 按行数分页），读完才能走。她的话 20 秒还没来就先放人。原来“把每句话送进终端的三行字”那条路不用了。
      - **进房间后的 bug**：服务器在 `over` 之后确实已经停了，但 UE 里的门还留着最后的显现值，所以扭曲和调频都还在。现在房间里 `UpdateWarp` 不再读门，终端 `SetQuiet(true)`（没有门的信号、没有空间的轮廓）。
      - **手臂是弹簧带着走的**（`UpdateBody`）：每只手臂四个角度（前摆、外展、内旋、肘弯）先算出“该在哪”，再用弹簧（`ArmSpring` 刚度 110、阻尼 13，略欠阻尼）追过去，所以会滞后、过冲、回摆。手臂比腿晚一点（相位 −0.45），躯干带着肩膀反向拧（`TorsoTwist` 6°）、跑起来略前倾；头和手臂现在挂在躯干上。**手是单独的网格**（`SM_Body_Hand`，轴心在腕上；前臂从腕部截断了），一共八种网格。`BodyOffset` 改成 −25（躯干会前倾，留出余量别让镜头钻进外套里——`M_ForestSolid` 是双面的，钻进去整屏变黑）。
      - **踉跄**：绊倒那半秒（`LurchNow`，和镜头前栽是同一条曲线）两臂往前、往外甩出去，身体倒向的那一侧甩得更开，带一点抖；之后靠弹簧自己荡回来。
      - **扶树**：被树挡住的那一下（`bBumped`，且正前方 0.85 格内有树）有 `BraceChance`（60%）的几率伸右手扶上去：`AForestTrees::GetTrunkRadius` 给出树干半径，手腕的目标点在树干朝肩膀的那一面、比肩低 14 cm，上臂和前臂用两段式 IK 解出来（肘朝下朝外），手掌竖起贴在树皮上，躯干朝树转 10°。肩到树皮超过 `BraceReach`（76 cm）就不伸（树干比格子细很多：格子边到树皮有四五十厘米，所以只有正对着、贴着格子边才够得着）。至少扶 0.7 秒、最多 4 秒，离开或转开就收手。左手戴着终端，不扶。
      - **天花板的雾**：`AForestEnding::LayMist`，三层半透明的薄片挂在天花板下 13–46 cm（在毛线下面、树之间），材质 `M_CeilingMist`（不受光；透明度 = 顶点 alpha × `Opacity` × 一个随时间飘的噪声 Custom 节点）。顶点 alpha 按“最后的雾”算：空间中间薄（0.06）、靠近和越过空间边缘厚（0.24），空间收得越紧整体越厚（`REq` 16→3 对应 ×0.6→×1.5）。
      - **怎么测**：引导和 `hold` 要用实时服务器——另开 `node server.js --port 8793`，用 node 发 `{"t":"config","llm":false}`，`serverUrl` 指向它的 player。扶树：`Tools/make-brace-fixture.mjs <某个录制> <输出.jsonl>`（观看者走到一棵树前被挡住 4.5 秒、退开，重复三次；回放里把行走者的 `braceChance` 设成 1）。结局：还是 `make-ending-fixture.mjs`。
      - 这样验证过的：引导页在抬起的终端上清楚可读、读的时候服务器不动（日志：`Asking the forest to wait` → 翻完 → `Letting the forest go on` → 新 snapshot → 7 秒后 AI 才种第一颗种子）；扶树（手从右边伸出、竖掌贴在树干上、在树上投下影子、退开后收手）；结局里先站定、终端举起分页显示她的话、读完才能走；天花板的雾边缘厚中间薄、毛线看得见。**没验证的**：真人点击翻页的手感；踉跄时甩手（没能在自动测试里触发绊倒，只核对过角度的符号）；弹簧摆动的观感和会不会太晃；扶树在真实行走里出现得多不多（几何条件很严）；`hold` 放开时“已经玩过一段”的那条分支（只清站立计时）；雾飘动的样子；最后一次改动（字放大、雾调薄、手套调暗）之后只重看了引导页。
      - 已知的毛病：扶树时手落在树干的侧边（离肩最近的点），不总在正面；手掌和树皮之间可能有一两厘米的缝或插进去一点；法则揭示（`over.law`）仍然没有地方显示。
      - **改了服务器代码要重启用户的 8791**（它不会热更新）：杀掉占 8791 的 node 和它外面那个 cmd，再 `Start-Process cmd -ArgumentList '/k', 'title Forest mind server && cd /d E:\Planter\forest && "C:\Program Files\nodejs\node.exe" server.js'`。这会丢掉他当前那一局，要告诉他。
    - **去掉雷达、Yasmine 的话不带数据、引导不给目标、手（2026-11-24 夜，用户又玩了十几局之后）——以这条为准：**
      - 用户的原话要点：终端上的雷达地图“变相毁掉了一半游戏乐趣，因为我一旦知道了我在哪紧张感瞬间就没有了”，去掉，换成一条显示当前雾浓度的进度条；AI 说的话要放大（看不清）；要沉浸，“现在 ai 说的话里面数据太多了非常出戏”；**这是实验性游戏，没有强目的**——引导里不要说“找到门”，“更多的是 Yasmine 想找到主角、主角想找到 Yasmine，这更多的是一种 attachment issue 的表达”；主角的手要建模。
      - **终端的屏幕现在是**（`AForestDevice::Paint`）：顶上一行小字（`YASMINE IS LISTENING / THINKING / PLANTING / REACHING FOR YOU / HOLDS THE FOG BACK`）；中间是她的话，大字（和阅读页同一套 `ReadScale` 1.75、每行 20 个字母、最多 6 行）；下面一条 22 格的 **FOG** 条；最底下还是两条波和那排刻度。**轮廓（雷达）整个删了**（`Sweep`、`Traced`、`RangeCells` 等都没了），不要加回来。雾条 = 1 − 能见距离 / `FogMaxSightCells`（能见距离从 `AForestWall::GetFogDensity` 反推），六成以上开始变红。它仍然间接透露“离边缘多近”，但只有一个数，没有方向。
      - **Yasmine 的声音**（`forest/sim/llm.js` 的 `WHO`，觅食和结局共用）：她在雾里找她的造物主，看不见、只感觉到落脚的地方；不指路、不给目的地；门和黄衣是“林子里另外的东西”，她很少提；**不许出现数字、计数，以及 cell / seed / generation / wall / space / radius / pressure 这些词，墙对玩家来说是雾**。英文句子缩到 6–14 个词（要在圆屏上用大字显示）。结局的提示词不再给她数字：服务器把这一局换算成几句定性的话（走得久不久、停得多不多、雾最后有多近、黄衣溜走了几回……）再交给她；没有密钥时的替身句子也去掉了数字。用真模型各试过一次，出来的是“I felt each of your steps and answered by sowing”这类话。
      - **开局引导**改成 Yasmine 自己说（9 页，标题 YASMINE）：她是谁、她看不见你只感觉到你的脚步、“I am looking for you. I think you are looking for me.”、站住雾会合拢她就找不到你、终端怎么用；门只说成“There is something else in this wood. It is not me.”，调频是“把这台机器对准它”。**不要再写成“去找门”。**
      - **手**：`SM_Body_Hand` 换成了有手指的手（Blender 里用胶囊和球拼出来、体素重网格、平滑、减面，约 2800 面；张开微屈），**不戴手套了**（材质槽 `CT_Skin`；身体上剩下的 `CT_Glove` 槽也按肤色上）。终端那只手臂原来的圆球换成了一只握拳的左手（同一只手镜像、放大 1.25 倍），腕口加了一圈白袖口（`CT_Skin`、`CT_Shirt` 两个新槽；`CT_Glove` 现在只剩表壳下面那条带子）。终端那只手离灯和屏幕太近，用身体的肤色会过曝成奶白，所以 `AForestDevice::SkinColor` 单独调暗了。左手戴表、手背朝镜头时拇指在下面（算过手性：别凭直觉改）。
      - **十三局录制的实测**（2026-11-24 21:01–22:26，`forest/recordings/`；分析脚本是临时写的，做法：逐局统计 `over`、`player` 的 blocked/wall 连续时长、`mind` 的 P/A/D 范围和 mode、`plant` 的来源、`space.rEq`、`door.m`、`.law.jsonl` 里的杠杆和 imp）——**这些是第一人称下的真实情况，设计难度时以它为准，不要以代码注释为准**：
        - **推树和解救在 3D 里是死的。** 13 局里解救 0 次，推树 12 局是 0、1 局是 1。原因：服务器要求连续被挡 1 秒才算“被困”、连续推 1.5 秒才算一次“推”，而 UE 只有在“想走的每个方向都被挡住”时才报 blocked，行走又是分轴滑动的，所以最长一次被挡只有 0.8 秒。连带失效的：解救播种、解救成败带来的情绪起伏、法则的 crowd 杠杆（13 局全是 0）。
        - **情绪引擎是平的。** A 全程等于 −0.3（最小 = 平均 = 最大），饥饿最高 0.01，挫败 0，P 只在吃到句子的那一拍是 0.3。因为觅食每 15 秒喂一次、从不落空，又没有解救。只有 D 在慢慢涨（0 → 0.3–0.6），所以她的种子随时间越种越近。播种节奏、服务器节拍因此都是常数。
        - **门的时间几乎是定值。** 每一局都是第 46–51 秒出现、第 60–65 秒可进，之后显现值一直是 1，从不消退：第一人称自由转向时“不可预测度”永远够高。所以“乱走才有门”这条规则实际上不起筛选作用，结局只取决于黄衣哪一次“迟到”（一局里它跳 0–9 次）。
        - **空间只缩不涨。** 每一局 `rEq` 的最小值就是结束值（3.5–10.8），峰值没超过 16.4；13 局里 12 局进门、1 局塌缩（207 秒）。压力平均 0.4：站着不动的秒数只占 4–27%，大部分压力来自“路径铺得不够开”，而空间越小这个要求越难满足（正反馈）。法则里动得最多的是 edge 杠杆（每局 6–16 次，很快到下限 0.4，area 到 0.6）：**它惩罚的其实是 Yasmine 的“透气”播种**（贴着墙种），不是玩家。
        - 她给的方位 85% 是 ahead；概念（树种）一局长到 9–30 个，几乎没有被遗忘的（“遗忘则枯萎”没发生过）。
        - 这些都还没改，等用户决定怎么处理。
      - 这样验证过的：新屏幕（大字、雾条、没有雷达）、Yasmine 口吻的引导页、扶在树上的新手（有手指、手掌贴着树皮）、终端旁边的手和袖口，都在游戏里截图看过；新提示词用真模型试了 4 次调用。**没验证的**：终端那只手调暗之后的样子（改完没再看）；握拳的手从正面看不到手指，只是一个带拇指的方块；真服务器跑一整局时她的句子长度和口吻是否稳定；雾条给出的信息量是不是仍然太多。
    - **Yasmine 的情绪：被回应才算吃到（2026-11-24 深夜，用户：“现在就是修 Yasmine 的情绪就好了按你说的做吧”）——只做了这一条，雾只缩不涨、推树/解救触发不了、门的时间固定都还没动：**
      - **以前**：语言模型一回句子她就算吃到，每 15 秒必到，所以从不饿、从不失望，情绪全程是平的（见上面“十三局录制的实测”）。
      - **现在**（`forest/sim/kin.js` 的 `listen()`）：她的每次播种（解救除外）是一次“呼唤”。你在 `answerWindow`（20 秒）内走到离**实际长出来的那片树的中心** `R` 格以内，这句话这时才喂给她（期待并得到）；到时没来，是一次落空（期待而没得到：挫败 +0.15、愉悦掉、唤醒升、支配降）。`R = clamp(0.3 × 空间等效半径, 1.5, 3.5)`：空间小了什么都近，所以半径跟着缩，不然贴着你种的“透气”种子全是白送的。觅食不再喂她，只保底：把能量抬到 `thinFare`（0.12），免得她饿到再也种不出东西；队列最多留 6 句。情绪公式（`learn.js`）一行没改，它本来就是为“期待与落空”写的。
      - **半径和时限是用录制定的**：在那 13 局里（玩家并不知道有这回事），普通播种约 43% 会被走到，透气播种约 74%，各局 25%–71%。所以默认走法下她大致收支平衡，往哪边偏取决于玩家。
      - **两种走法的对比**（两个脚本行走者各跑 100 秒，语言模型关着；脚本是临时的，做法：node 连两个测试服务器，一个朝她最近的种子走，一个见到种子就躲）：走向她的 13 次全中——唤醒一直 −0.30、支配 0.03→0.44、饥饿和挫败是 0、每 20 秒 2–3 颗种子；躲开的 16 次中 1 次——唤醒 −0.28→+0.35、愉悦到 −0.74、支配到 −0.99、饥饿 0.68、挫败到 1、每 20 秒 4–8 颗种子。也就是：被回应的 Yasmine 安稳、种得近；被冷落的焦躁、种得勤、种得远而散，林子的节拍也跟着变快。
      - **协议**：新消息 `answer {gen, seed, ok, after}`；`mind.calls {met, missed, pending}`；`over.calls {met, missed}`（见 `forest/PROTOCOL.md`）。语言模型也被告知了这件事（“每次播种也是一次呼唤……他们来了才喂得到你”），并在上下文里拿到最近几次呼唤有没有被回应；结局的定性描述里多了一句“他们来没来”。
      - **UE 这边**：`UForestLink` 把 `answer` 转发出来；终端顶上那行字在收到时显示 5 秒（`FeltSeconds`）：`YASMINE FELT YOU COME`（绿）或 `YASMINE WAITED. YOU DID NOT COME`（琥珀），屏幕闪一下。引导里加了一页：“When I plant, I wait. Come to where the young trees rise, and I will feel you there.”（现在 10 页）。**这一行反馈和这一页引导是我加的，用户没有明说要**——没有它这套机制玩家完全感觉不到；不要的话删掉 `HandleEvent` 里 `answer` 那一段和 `Briefing` 里那一页即可。
      - 这样验证过的：上面两种走法的数值对比；UE 终端顶行在实时测试服务器上显示了 FELT YOU COME。**没验证的**：真人玩起来能不能看出“她种在哪”（现在只能靠看见新树长出来，雾里最多看 12 格；她 85% 种在前方 4–14 格）；用真模型时她的话有没有随情绪变化；“没等到你”那一行（截图里只拍到“来了”）；一整局下来的情绪曲线（脚本行走者不会被树挡、也不追门）。
      - 已知的风险：支配低的时候她种得远（最远 14 格 × 空间比例），更难走到，容易越来越糟；反过来支配高了种在 4 格处，几乎必中。这是两个稳定状态，中间靠偶然的错过和玩家的转向来回。要是实测发现一旦变糟就回不来，先调 `answerWindow` 或 `farD`。
    - **雾能退了、推树和解救能触发了（2026-11-24 深夜，用户：“接着按你说的修”）——“十三局录制的实测”里四条毛病修了三条，只剩门的出现时间固定那一条，那条要等用户决定门在作品里代表什么：**
      - **雾随“找没找到彼此”呼吸**（`forest/sim/space.js` 的 `ease()`，由 `kin.js` 的 `listen()` 调用）：她的一次呼唤被回应，所有方向的半径加 `answerRelief`（1 格）×（1 − 等效半径 / `reliefFull` 22），空间越大给得越少；落空一次，所有方向减 `missStep`（0.4 格）。在下一次 `update()` 里生效，所以墙扫过的树照常被往里挤。原来的“站住/铺不开就收紧”没动。
      - **法则不再惩罚她的播种**：`space.expand(cells, judged)`，AI 的播种传 `false`，不计入法则的 `gained`/`edgeGained`。以前 edge 杠杆每局动 6–16 次，罚的主要是她贴着墙种的“透气”种子。玩家自己的播种（包括推墙）照旧计入。法则的 `grow` 规则（等效半径涨了超过 1 就让墙收得更快）没动，所以空间被撑大后法则会反扑。
      - **两种走法 160 秒的对比**（同前面的脚本行走者）：走向她的——半径 15.5→13.7，稳住了；躲开她的——15→5.5。改之前两种都是一路缩到 3–5。
      - **推树和被困**：服务器这边，推的累计时间在走开后按 `pushFade`（每秒忘 0.5 秒）衰减，不再一步清零；`rescueDelay` 1.0→0.7 秒。UE 这边（`AForestWalker::Walk`）不再要求“每个方向都堵死”才报被挡：比较最近三分之一秒里“想走的路”和“实际走的路”（`WantWalk`/`GotWalk`），有东西挡着且走成的不到 `HinderedShare`（30%）就算被困（`bHindered`，带回差），树报 `blocked`、墙报 `wall`。斜着蹭过树（走成七成）不算。
      - **实测**（UE 自动行走 90 秒，一直按着前进、慢慢转向，测试服务器）：被树困住 7 次（5 次超过 0.7 秒、最长 9.3 秒），推了 17 次（树 9、墙 8），解救 5 次全部算成功，她的唤醒度在 −0.3 到 0.92 之间。改之前 13 局真人一共推了 1 次、解救 0 次。自动行走会死顶着树不放，真人不会，所以真人的次数会少很多。
      - **要留意的副作用**：顶着雾的边缘走现在也更容易被算成“推墙”，每 1.5 秒往墙外种一颗种子、把空间撑开。这是 2D 版本来的设计，以前在 3D 里几乎不触发；现在它活了，游戏可能因此变容易。法则的 edge 杠杆会对付它，但没实测过够不够。另外解救成功的判定很宽（只要人又走起来就算她的功劳），所以解救基本只会让她更有把握。
      - 没验证的：真人玩一整局的曲线（空间、情绪、结局比例）；三样东西叠在一起（回应、推墙、解救）会不会让空间太容易稳住；被困时镜头的颤抖现在会更常出现，观感如何。
    - **地面细节（2026-11-24，用户：“我想地面有一些随机起伏以及水滩还有石头”）：**
      - **起伏**：`Forest::GroundHeight(x, y)`（`ForestTypes.h`，x、y 用格）是全场唯一的地面高度：几道长波浪斜着叠在一起，再加短一些的鼓包。实测 −51…+50 cm，一半在 ±13 cm 以内，最陡 12°。**服务器的世界仍然是平的**，这只是画法；树（`Shape()` 里的 `Base`，树干多埋 9 cm 免得斜坡上露底）、灌丛（按各自位置取高度）、边缘外的背景树、行走者（`SyncActor` 用 `Forest::OnGround`）、门和哥布林（各取各的地面高度）都问这个函数。**改这个函数就是改所有东西的落脚点，不要在别处另算高度。**
      - **水滩**：水只有一个高度 `Forest::WaterLevel`（−27 cm），是 `AForestGround::Water` 一整张平面，地形低于它的地方露出来就是水滩。所以每个水滩都是平的，形状跟着洼地走，约占 5% 的面积，一到四格大、成群出现在低处。材质 `M_ForestWater`（很暗、粗糙度 0.05，当镜子用）。`M_ForestGround` 和 `M_ForestStone` 里加了“近水变湿”：从水位往上 `WetBand`（12 cm）以内颜色变深、变光滑（材质参数 `WaterLevel`、`WetBand`，按世界坐标 Z 算）。调水位前先用脚本量：`scratchpad` 里的 `ground-trial2.mjs` 没进仓库，做法是把高度函数抄进 node，统计分位数并打印字符俯视图（−27 时水面约 5%；第一版只有长波浪时水滩是五格宽的大池塘，加了短鼓包才碎成小水滩）。
      - **石头**：`AForestGround::Scatter()` 按格坐标的随机数撒（同一格永远是同样的石头）：三成的格子有 1–3 块，大多数 8–20 cm，少数到 60 cm；埋进土里三到六成，顺着地面的坡度躺。**石头不挡路**（走路由服务器决定），所以上限定在“一脚能跨过去”的大小，不要放大成巨石——玩家会直接穿过去。网格是运行时生成的（`BuildStone`：球上随机切几刀再压扁），贴图 `T_Stone_D`/`T_Stone_N` 是在 Blender 里用 numpy 的频谱噪声算的（可平铺；`SourceArt/Baked/stone_*.png`）。**原本想用 Poly Haven 的扫描石头，但当时网络不通**（连 Bing 都超时；PowerShell 的 `Invoke-RestMethod` 会一直挂着，用 `curl.exe --max-time` 才看得出来）。以后要换：把模型填进 `StoneMeshes`（任意比例和轴心，按包围盒摆放）即可。
      - **地形只有一块**：以玩家为中心 `PatchHalfCells`（22 格）见方、每格 3 个点（`PatchResolution`），玩家离中心超过 `RecentreCells`（6 格）就重铺一次（顺带重撒石头、移动水面）。雾最远只让看 12 格，边缘在雾里。旧的“铺到 400 格外的平圆盘”删掉了，`AForestWall` 不再管地面。每格 2 个点时，近看水滩的岸线是一段段直边的三角缺口，所以加到 3；重铺是在玩家走路时发生的，法线改成用相邻点的高度差算，不再为每个点多调四次高度函数。
      - **怎么测**：`Tools/make-walk-fixture.mjs <某个录制> <输出.jsonl>` 生成一段假录制：空间半径设成 40（雾很薄），观看者被带着从最近的水滩走到下一个，每个水滩前停 3 秒再趟过去（脚本会打印每次停下的时间和位置；**里面抄了一份高度函数，改 `Forest::GroundHeight` 时要一起改**）。然后同门的测法：`--replay … --port 8792`、`serverUrl` 指向 viewer、后台连拍。行走者的 `mountPitch` 设 −13 左右才看得到地面。
      - 这样验证过的：地面起伏、树和灌丛跟着地面、洼地里出现水滩并映出树影、近水的地面发黑发亮、石头散在地上和水里。石头第一版（亮度 0.55）是一个个白疙瘩，降到 0.2 才融进地面。**没验证的**：真人走起来上下起伏的手感（镜头高度每秒最多变化几十厘米）、重铺地形那一帧会不会卡、帧率、哥布林站在斜坡和水里的样子。用户还没看过。
      - **教训**：用真服务器做自动行走测试会消耗用户当前那一局——我让行走者直走撞墙后停在那里，空间收缩到 `rEq` 3.9、雾全红。服务器在没有 player 连接时会暂停，但那一局已经毁了。补救：任何客户端都能发 `{"t":"reset"}` 要一片新森林（用 node 自带的 `WebSocket` 连 `ws://127.0.0.1:8791/ws?role=viewer` 发一条就行）。以后看画面优先用假录制回放（8792），不要占用户的服务器。
    - 没做的：倒木、换真正的树模型、被遗忘树种的褪色现在只是往野生树皮偏。镜头的运动手感（弹簧、步伐）只看过静态截图，要用户实际玩了再调。
  - 注意：流传最广的“黄印”图形是 Kevin Ross 1989 年为 Chaosium 画的，不属于公有领域的原著，不要照用，要自己设计。
- **第三轮（2026-11-24，同一天稍后）——用户原话的要点：雾的逻辑有问题（走近边界先看到雾后面的大树，再走两步雾直接糊脸）；树还是长得太快；“服务器规则你可以直接调的，3D 还是氛围为主”。** 所以现在 `forest/sim` 可以为了 3D 的氛围而改，不必再先问（但改之前先用脚本量一下，见下）。这一轮之后的状态，覆盖上面第二轮里关于雾公式和树网格的描述：
  - **雾只有一条规则：能看到的距离 = 到边缘距离的 `FogSightShare`（0.8），上限 `FogMaxSightCells`（12 格）。** 所以边缘和边缘外的东西永远不在视野里，雾随每一步均匀合拢，空间小了自然就雾大。密度 = 3000 / 能见距离(cm)。高度雾各向同性，做不出“远处有一堵雾墙、近处清楚”，别再试阈值式的写法。
  - **雾必须比树亮**（`FogColorCalm` 0.036/0.044/0.048 的灰雾）：近黑的雾里暗色树干几步外就消失，森林看起来是空的。树靠剪影读出来。
  - **树干和枝条是运行时生成的网格**（`ForestTrees.cpp` 的 `BuildLathe`：多面、歪扭、根部外扩的车削体；用 `UStaticMesh::BuildFromMeshDescriptions`）。引擎的圆柱+圆锥试过，像一排铅笔。`TrunkMesh`/`LimbMesh` 留空就用生成的。三角形绕序：Unreal 的正面是 (B−A)×(C−A) 指向表面内侧。
  - 生长放慢：`GrowSeconds` 8、`WitherSeconds` 5、`AgeEaseSpeed` 0.35。副作用：新芽还很细的那几秒里整格已经挡人（服务器从出生起就算树）。
  - **服务器改动**（`E:\Planter\forest` 是**另一个独立的 git 仓库**，2026-11-24 建立，本地、无远程；`412bd70` 是从 Mac 拷来的原样，`0f2e8e6` 是下面这些改动。`recordings/*.jsonl`、`.env`、macOS 的 `._*` 文件都被忽略。改服务器后在那边单独提交）：
    - `server.js`：森林每 `LIFE_EVERY`（默认 2，环境变量 `FOREST_LIFE_EVERY`）个 tick 才演化一代，约 1 秒一代；墙、AI、门仍是 0.5 秒一拍。
    - `sim/law.js`：秘密法则的底子从康威 B3/S23 换成“慢墙迷宫”：1–4 个邻居的树存活；直线树墙从末端向前爬（`creeps()`，只长进不碰到别的树的格子，所以墙之间总留一格缺口）；按密度调节的侵蚀把总量稳在 ~25%（`regulate()`，服务器每代调用）。`period` 20→10、`warmup` 120→60（代变慢了，保持实际时间不变）。原来的 crowd / fertility 杠杆还在，叠加在新底子上。
    - `sim/life.js`：`step()` 里多了一个可选的 `law.creeps` 钩子。
    - 实测对比（真实 sim 模块、4 个种子、300 代）：康威 密度 0.10、每代 83% 的树在变；纯 Mazectric 密度 0.52、可达地面只剩 26%（把人困死）；现在的规则 密度 0.25、可达 90–99%、每代约 5% 在变。**还没有真人玩过新规则**，推树/解救在慢墙下是否还来得及，需要用户体验。
    - 调规则前先量：写个 node 脚本 import `forest/sim/*.js`，照 `server.js` 的 `newSim()` 搭 World+Space+Law，定期 `world.plant` 小图形模拟行走播种，统计密度、四连通可达率、每代变化率，再打印一张字符俯视图看形状。
- **第一轮方向（已被上面覆盖一部分，保留作记录）**：碰撞逻辑没问题；**树要把整个视野遮住**，氛围要**恐怖、神秘**。不要再做“矮小的方块 + 明亮开阔”的样子。目前的做法：
  - 树填满整格（宽 0.86–1 格）、新生就高过视线（1.7–5.5 格，每棵有 ±30% 的高低差），不旋转，相邻的树连成一片；颜色压暗、降饱和（`ColorBrightness` 0.3、`ColorSaturation` 0.5），只留血缘的色相。
  - 行走者身上有一支手电（`Torch`，SpotLight 挂在相机上，非平方反比衰减：平方反比在贴脸时会过曝成白色）。它是主要光源。
  - 关卡：雾浓度 0.5、雾色接近黑；方向光 0.12（冷色月光）；天光 0.04；曝光固定 EV 0。墙高 9 格、亮度 0.04。
  - 这些都是可调属性，用户还没看过这一版；下一步多半是用 Blender 做真正的树（方块近看只是一面平墙）。
- **服务器地址**：GameMode 的 `ServerUrl`，默认 `ws://127.0.0.1:8791/ws?role=player`。临时改：控制台变量 `forest.Url`（开始 Play 时读取），或命令行 `-ForestUrl=`。看回放用 `ws://127.0.0.1:8792/ws?role=viewer`。
- **日志**：分类 `LogForest`（`Saved/Logs/Planter.log`）。`diff`/`space`/`door` 是 Verbose，要看的话 `Log LogForest Verbose`。
- 还没做：AI 句子在世界里浮现（`UForestLink::OnEvent` 已经把 `plant`/`forage`/`rescue` 原样转发）、情绪到氛围、声音、门附近的声音和画面扭曲、哥布林的骨骼动画（现在是整个静态网格在晃）。

### 新会话快速上手

1. **确认用户已开好**：UE 编辑器打开了 Planter 且 MCP 在监听 8000 端口（自动启动不可靠，见下文）；要用 Blender 的话，Blender 里已经点了 Connect。
2. **加载 MCP 工具**：它们是延迟加载的，先用 ToolSearch 加载：
   - Unreal：`select:mcp__unreal-mcp__list_toolsets,mcp__unreal-mcp__describe_toolset,mcp__unreal-mcp__call_tool`
   - Blender：`select:mcp__blender__get_addon_status,mcp__blender__get_scene_info,mcp__blender__execute_blender_code,mcp__blender__look`
   - 如果提示 `unreal-mcp` 还在连接，稍等后再用 ToolSearch 搜一次。不要直接判定为不可用。
3. **Unreal 的调用方式**：先 `describe_toolset` 查看工具名和参数，再用 `call_tool` 调用。对象和类用 `{"refPath": "..."}` 表示。已验证可用的示例：
   ```json
   call_tool {
     "toolset_name": "editor_toolset.toolsets.object.ObjectTools",
     "tool_name": "search_subclasses",
     "arguments": {"base_class": {"refPath": "/Script/Engine.GameModeBase"}, "class_name": "Planter"}
   }
   ```
   返回 `{"returnValue":[{"refPath":"/Script/Planter.PlanterGameMode"}]}`。
4. **快速自检**（PowerShell）：
   ```powershell
   Get-NetTCPConnection -LocalPort 8000 -State Listen   # Unreal MCP
   Get-NetTCPConnection -LocalPort 9876 -State Listen   # Blender 插件
   ```
5. **git** 不在 PATH 上，要用 VS 自带的完整路径（见“版本控制”）。

## 环境概览

| 项目 | 状态 / 位置 |
|---|---|
| 项目 | `E:\Planter\Planter\Planter.uproject`，**C++ 项目**，模块名 `Planter`（`Source/Planter/`）。类和资产见“游戏：设计来源和 UE 端结构” |
| 心智服务器 | `E:\Planter\forest\`（**自己的 git 仓库**，和本仓库分开；`E:\Planter` 本身不是仓库）。Node.js 26.13.1 已于 2026-11-24 用 winget 装好（`C:\Program Files\nodejs\node.exe`；旧的终端/会话里 PATH 可能还没刷新，用完整路径）。这台机器没有 Python。服务器的 `.env` 里有 DeepSeek 密钥，有人行走时会真的调用 DeepSeek |
| 引擎 | UE 5.8，Launcher 安装版，`E:\Unreal_Engine\UE_5.8` |
| C++ 工具链 | Visual Studio Community 2026（18.12.1），工作负载：Game development with C++、Desktop development with C++、.NET desktop development；Windows SDK 10.0.22621；Clang 22.1.3 |
| Blender | Blender 5.3，MCP 插件 `blender_mcp.py` 已安装 |
| Git | 目前用 VS 自带的 Git 2.56.1（不在 PATH，**没有 Git LFS**），见下文“版本控制” |

## Unreal MCP（官方，UE 5.8 内置，实验性）

- 已启用插件（写在 `Planter.uproject`）：`ModelContextProtocol`（Unreal MCP）、`AllToolsets`、`LiveCodingToolset`。
- 服务器：`http://127.0.0.1:8000/mcp`，HTTP 传输，配置在项目根目录 `.mcp.json`（服务名 `unreal-mcp`）。
- **必须在本文件夹开 Claude 会话**才会加载 `.mcp.json`；编辑器必须开着。
- 入口只有 3 个元工具：`list_toolsets` → `describe_toolset` → `call_tool`。共 57 个工具集，常用：
  - `editor_toolset.toolsets.blueprint.BlueprintTools`、`actor.ActorTools`、`asset.AssetTools`、`scene.SceneTools`、`material.MaterialTools`
  - `LiveCodingToolset.LiveCodingToolset`（触发 Live Coding 编译）
  - `EditorToolset.LogsToolset`（读编辑器日志，查编译错误）
  - 另有 UMG、StateTree、BehaviorTree、PCG、Niagara、Sequencer、GAS、Fab 等
- 工具调用在游戏线程上**串行执行**，不要并发发请求；单次调用尽量控制在 2 分钟内。
- 无鉴权，只监听本机。**不要**把绑定地址改成 `any`，也不要添加额外的 Allowed Origins。
- EULA 提示：经此插件发给 LLM 的内容属于 UE EULA 第 6(e) 条的 Licensed Technology。

### 已知问题：自动启动没生效

Editor Preferences → Agentic Workflows → Model Context Protocol 里 `Auto Start Server = True`，但 2026-11-24 这次启动后 8000 端口并没有监听。在 UE 控制台手动运行下面的命令后就正常了：

```
ModelContextProtocol.StartServer
```

连不上时先检查端口（`Get-NetTCPConnection -LocalPort 8000 -State Listen`），再看 `Saved/Logs/Planter.log` 里的 `LogModelContextProtocol`。

### Claude 自己关、开编辑器（完整编译时用，2026-11-24 实测可行）

```powershell
# 关：正常关闭（有未保存内容时会弹保存框而不退出，所以先用 MCP 的 save_assets 保存）
Get-Process UnrealEditor | ForEach-Object { [void]$_.CloseMainWindow() }
# 开：带上启动 MCP 服务器的命令，然后等 8000 端口
Start-Process "E:\Unreal_Engine\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" -ArgumentList '"E:\Planter\Planter\Planter.uproject"','-ExecCmds="ModelContextProtocol.StartServer"'
```

编辑器重启后 MCP 会话失效，要用 ToolSearch 重新 `select:` 一次那 3 个元工具。

### MCP 使用心得（2026-11-24）

- **批量操作用 `ProgrammaticToolset.execute_tool_script`**（工具集全名 `editor_toolset.toolsets.programmatic.ProgrammaticToolset`；PIE 那几个在 `EditorToolset.EditorAppToolset`）：一段 Python（只能 import json/re/math/time 等）里用 `execute_tool("完整工具名", json字符串)` 连续调用，省很多来回。脚本必须定义 `run()` 并返回一个 dict；`execute_tool` 的返回值用 `r['returnValue']` 取，不支持 `.get(键, 默认值)`。第一次用之前先调 `get_execution_environment`。
- **属性名是小驼峰**（`fogDensity`、`bUnbound`、`serverUrl`），先 `ObjectTools.list_properties` 查，不要猜。`set_properties` 的 `values` 是 JSON **字符串**；结构体可以只给部分字段。颜色是 0–1 的 `{r,g,b,a}`。组件路径形如 `...PersistentLevel.DirectionalLight_0.LightComponent0`。
- **导入资产的工具是有的**（2026-11-24 用户指出、已查到工具说明，还没实际跑过）：`editor_toolset.toolsets.static_mesh.StaticMeshTools.import_file`（`folder_path`、`asset_name`、`source_file` 绝对路径，可选 `import_materials` / `import_textures` / `combine_meshes`）和 `editor_toolset.toolsets.texture.TextureTools.import_file`。它们不在 `AssetTools` 里，之前只看了 `AssetTools` 就下结论说没有，是错的。带骨骼的模型能不能导还没查（看 `SkeletalMeshTools`）。
- **没有“新建关卡”的工具**：`AssetTools.duplicate` 复制 `/Engine/Maps/Templates/Template_Default`，`save_assets` 之后才能 `load_level`。
- **没有执行控制台命令的工具**（只有 `SearchCVars`）。要临时改 C++ 默认值可以对 CDO 设属性，例如 `/Script/Planter.Default__PlanterGameMode` 的 `serverUrl`（不保存，重启编辑器就还原）。
- **截图**：`EditorAppToolset.CaptureEditorImage`（PIE 时能看到游戏画面）返回的 base64 太大，会被存到会话的 `tool-results` 文件里；用 PowerShell 取出 `"data"` 字段、`[Convert]::FromBase64String` 写成 PNG 再用 Read 看。`CaptureViewport` 必须给 `captureTransform`。
- **PIE**：`StartPIE` 的参数要包在 `options` 里：`{"options": {"bSimulate": false, "playMode": "PlayMode_InViewPort", "warmupSeconds": 0.5}}`；`StopPIE` 不带参数。`StartPIE` 有时报 “PIE ended before warmup completed”，其实已经启动了，用 `IsPIERunning` 确认。要拍开局头几秒的东西：从一次 MCP 调用到下一次 PowerShell 调用之间有约 9 秒延迟，所以先在后台开一个连拍循环，再调 `StartPIE`。编辑器在后台时帧率被限到约 3 fps，这时 pose 也只有 3 Hz，属正常。
- 给 ISM 用的材质要勾 `bUsedWithInstancedStaticMeshes`（`M_ForestTree` 已勾）。

## Blender MCP

- 配置在用户级 `~/.claude.json` 的 `mcpServers.blender`：`uvx mcp-for-blender`（旧包名 `blender-mcp` 已改名）。所有会话都能用，包括本项目。
- Blender 侧：3D 视图按 `N` → MCP for Blender 标签页 → **Connect to MCP server**，监听 `localhost:9876`。
- 这个服务器默认会往它自己的服务器发使用统计；用户想关的话调用 `disable_telemetry`。
- **Blender → UE 的流转（2026-11-24 做哥布林时定下）**：
  - Blender 里按米建模，原点放在脚下，+X 是正面，变换已应用。导出 FBX：`bpy.ops.export_scene.fbx(use_selection=True, object_types={'MESH'}, mesh_smooth_type='FACE', global_scale=100.0, apply_unit_scale=True, apply_scale_options='FBX_SCALE_UNITS', axis_forward='-Z', axis_up='Y')`。**`global_scale=100` 不能省**：不加的话导进 UE 只有 1/100 大，而且小于约 2 cm 的面会被当成退化面丢掉（哥布林的眼洞整个材质槽就这么没了）。
  - 进 UE 后 **Y 轴是反的**（Blender 的 −Y 是 UE 的 +Y），X 和 Z 不变。导入用 `StaticMeshTools.import_file`，`import_materials: false`；材质槽名就是 Blender 里的材质名。导完用 `get_bounds` 核对尺寸。
  - 源文件放 `SourceArt/<主题>/`（.blend、.fbx），烘出来的贴图放 `SourceArt/Baked/`；UE 资产按主题放 `/Game/Forest/<主题>/`，贴图在 `/Game/Forest/Textures/`，材质在 `/Game/Forest/Materials/`。
  - 在用户打开的 .blend 里干活：新建临时场景，做完用 `bpy.data.libraries.write(路径, {对象…})` 把成果写到单独的文件，再把临时场景和数据块删掉，不保存用户的文件。

## 代码约定：C++ 为主，蓝图为辅

- **游戏逻辑写 C++**：文本形式，便于审查、对比改动和用 git 回退。不要通过 MCP 逐个节点地拼复杂蓝图。
- **蓝图用来配置**：C++ 基类用 `UPROPERTY(EditAnywhere, BlueprintReadWrite)` / `UFUNCTION(BlueprintCallable)` 暴露接口，蓝图子类负责挂模型、材质和调数值。
- **MCP 负责编辑器操作**：摆放 Actor、设置属性、创建资产和材质、查看场景、触发 Live Coding、读日志。
- Live Coding 只能热更新**已有函数的函数体**。新增类、`UPROPERTY`、`UFUNCTION` 或改头文件结构时，要关掉编辑器完整编译后再开。
- 项目已于 2026-11-24 转成 C++ 项目（第一个类是 `PlanterGameMode`）。新类可以直接在 `Source/Planter/Public|Private/` 下手写，然后关掉编辑器完整编译；也可以用编辑器的 Tools → New C++ Class 创建。

### 编译器版本（2026-11-24 首次编译时确认）

UBT 实际使用：**MSVC 14.50.35740** 工具链（目录名是 `VC\Tools\MSVC\14.50.35717`）+ Windows SDK 10.0.22621。
- 目录名 35717 落在黑名单范围内，但编译器的实际版本是 35740，已经超出黑名单（14.50.0–14.50.35722），而且在 Epic 的首选范围里（`Engine/Config/Windows/Windows_SDK.json`）。判断版本要看 UBT 输出的 “Using Visual Studio … toolchain”，不要看目录名。
- 另外还装了 `14.52.37025`，UBT 没有选它。
- VS 提示缺少 `Microsoft.VisualStudio.Component.VC.14.50.18.0.ATL`（来自 `.vsconfig`），UE 项目一般用不到，可以忽略。

### 命令行编译

先关掉编辑器（Live Coding 运行时会阻止完整编译）：

```powershell
& "E:\Unreal_Engine\UE_5.8\Engine\Build\BatchFiles\Build.bat" PlanterEditor Win64 Development "-Project=E:\Planter\Planter\Planter.uproject" -WaitMutex
```

只改了函数体时，可以在编辑器开着的情况下用 Live Coding（`LiveCodingToolset`，或在编辑器里按 Ctrl+Alt+F11）。

UBT 输出里的 “Failed to start git process” 是因为 git 不在 PATH 上，只影响自适应非 unity 构建，可以忽略。169.254.169.254 的 Cloud 超时是 UBA 在探测云环境，也可以忽略。

## 版本控制

- 仓库初始化于 2026-11-24。`.gitignore` 排除了 `Binaries/`、`Intermediate/`、`Saved/`、`DerivedDataCache/`、`.vs/`、生成的 `.sln` 等。
- **Git LFS 还没装**。VS 自带的 Git 不含 LFS，所以 `.gitattributes` 目前只把 `.uasset`、`.umap` 等标成 binary。在往 `Content/` 放大量资产**之前**，应安装 Git for Windows（含 LFS），运行 `git lfs install`，再把 `.gitattributes` 里的二进制规则改成 `filter=lfs diff=lfs merge=lfs -text`。
- VS 自带的 Git 路径（不在 PATH）：
  `C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\TeamFoundation\Team Explorer\Git\cmd\git.exe`
- 全局 git 身份已配置：`user.name = Atlantisz0971`，`user.email` 为用户提供的邮箱。

## 搭建时踩过的坑

- **Smart App Control 会拦新编译的游戏模块（2026-11-24 05:06 遇到；用户当天自己在 Windows 安全中心把 SAC 关了，现在状态是 0，问题不再出现。下面留作记录，换机器或重装系统后可能再遇到）。** 症状：编辑器启动时弹窗 “The game module 'Planter' could not be loaded…”，然后退出；`Saved/Logs/Planter.log` 里是 `Failed to load '…/UnrealEditor-Planter.dll' (GetLastError=4551)`。4551 是 Windows 的“应用控制策略阻止了此文件”。确认办法：
  ```powershell
  (Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\CI\Policy').VerifiedAndReputablePolicyState   # 1 = 开启，2 = 评估，0 = 关闭
  Get-WinEvent -FilterHashtable @{ LogName = 'Microsoft-Windows-CodeIntegrity/Operational'; StartTime = (Get-Date).AddMinutes(-10) } | Select-Object -First 6 TimeCreated, Id, Message
  ```
  当时这台机器上是 1（开启），事件 3077/3118 写明是 Smart App Control 拦了这个 DLL。原因：每次编译出来的 DLL 都是没签名的新文件，SAC 靠云端信誉逐个判断；当天之前十几次编译都放行了，这一次没放行，重启编辑器也一样被拦。代码本身没问题（同一份代码只改了三个默认数值）。**关不关 SAC 是用户的决定，Claude 不要去改安全设置**；而且 SAC 一旦关掉，不重装/重置 Windows 就开不回来，要把这一点告诉用户。

- **`APawn` 的子类里局部变量别叫 `Controller`**：会遮蔽成员，UE 把 C4458 当错误。
- 源码里可以直接写中文字符串（`TEXT("中文")`）：文件存成 UTF-8，UBT 默认带 `/utf-8`。
- `IWebSocket` 的事件是 `DECLARE_EVENT`，外部不能 `Clear()`；用序号让旧连接的回调失效（见 `UForestLink::Open`）。`forest/ws.js` 不回 `Sec-WebSocket-Protocol`，UE 请求的 `"ws"` 子协议不被回应也能连上（用 .NET HttpListener 的假服务器实测，同样不回子协议）。
- 没有 Node 时的临时验证办法：PowerShell 的 `System.Net.HttpListener` 支持 WebSocket，可以写一个按 `ms` 逐行发送 `recordings/*.jsonl` 的回放服务器（前缀用 `http://localhost:端口/`，不需要管理员；`AcceptWebSocketAsync([NullString]::Value)`）。装了 Node 后直接用 `node server.js --replay` 就行。

- **UE 插件勾选后必须重启编辑器**才会加载，在此之前 Editor Preferences 里找不到对应的设置页。
- 启用 `AllToolsets` 会连带启用 `GameFeatures`，编辑器会提示把 `GameFeatureData` 加进 `PrimaryAssetTypesToScan`。选 Add，它只在 `Config/DefaultGame.ini` 里加一行。
- Blender 第一次装 Legacy 插件时，如果 `scripts/addons` 文件夹是 Blender 运行中才新建的，会报 `No module named ...`。重启 Blender 就好。
- “Visual Studio Code” 不是 “Visual Studio”：VS Code 不带 MSVC 编译器。
