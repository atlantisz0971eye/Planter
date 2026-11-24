# Planter — 工作流桥接说明

这份文件给之后在本项目里工作的 Claude 会话看：记录已经搭好的工具链、怎么连上 Unreal / Blender、写代码的约定，以及搭建时踩过的坑。环境有变化时请更新这里。

最后更新：2026-11-24

## 环境概览

| 项目 | 状态 / 位置 |
|---|---|
| 项目 | `E:\Planter\Planter\Planter.uproject`，目前是**纯蓝图项目**（还没有 `Source/`），`Content/` 为空 |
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

## Blender MCP

- 配置在用户级 `~/.claude.json` 的 `mcpServers.blender`：`uvx mcp-for-blender`（旧包名 `blender-mcp` 已改名）。所有会话都能用，包括本项目。
- Blender 侧：3D 视图按 `N` → MCP for Blender 标签页 → **Connect to MCP server**，监听 `localhost:9876`。
- 这个服务器默认会往它自己的服务器发使用统计；用户想关的话调用 `disable_telemetry`。
- Blender → UE 的资产流转约定还没定（导出格式、`Content/` 目录结构），第一次做时请补到这里。

## 代码约定：C++ 为主，蓝图为辅

- **游戏逻辑写 C++**：文本形式，便于审查、对比改动和用 git 回退。不要通过 MCP 逐个节点地拼复杂蓝图。
- **蓝图用来配置**：C++ 基类用 `UPROPERTY(EditAnywhere, BlueprintReadWrite)` / `UFUNCTION(BlueprintCallable)` 暴露接口，蓝图子类负责挂模型、材质和调数值。
- **MCP 负责编辑器操作**：摆放 Actor、设置属性、创建资产和材质、查看场景、触发 Live Coding、读日志。
- Live Coding 只能热更新**已有函数的函数体**。新增类、`UPROPERTY`、`UFUNCTION` 或改头文件结构时，要关掉编辑器完整编译后再开。
- 第一个 C++ 类用编辑器的 Tools → New C++ Class 创建，它会生成 `Source/`、`.Build.cs`、`.Target.cs`，把项目转成 C++ 项目。

### 编译器版本注意

装了两个 MSVC：`14.50.35717` 和 `14.52.37025`。
- `14.50.35717` 在 UE 5.8 的**黑名单**里（`Engine/Config/Windows/Windows_SDK.json` 的 `BannedVisualCppVersions`，范围是 14.50.0–14.50.35722，会触发内部编译器错误），UBT 会跳过它。
- 实际会用 `14.52.37025`：不在黑名单，但也不在 Epic 的首选列表里，编译时可能出现版本警告，可以忽略。
- 第一次 C++ 编译时，请在 UBT 输出里确认实际选中的编译器版本，并把结论补到这里。

## 版本控制

- 仓库初始化于 2026-11-24。`.gitignore` 排除了 `Binaries/`、`Intermediate/`、`Saved/`、`DerivedDataCache/`、`.vs/`、生成的 `.sln` 等。
- **Git LFS 还没装**。VS 自带的 Git 不含 LFS，所以 `.gitattributes` 目前只把 `.uasset`、`.umap` 等标成 binary。在往 `Content/` 放大量资产**之前**，应安装 Git for Windows（含 LFS），运行 `git lfs install`，再把 `.gitattributes` 里的二进制规则改成 `filter=lfs diff=lfs merge=lfs -text`。
- VS 自带的 Git 路径（不在 PATH）：
  `C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\TeamFoundation\Team Explorer\Git\cmd\git.exe`
- 全局 git 身份已配置：`user.name = Atlantisz0971`，`user.email` 为用户提供的邮箱。

## 搭建时踩过的坑

- **UE 插件勾选后必须重启编辑器**才会加载，在此之前 Editor Preferences 里找不到对应的设置页。
- 启用 `AllToolsets` 会连带启用 `GameFeatures`，编辑器会提示把 `GameFeatureData` 加进 `PrimaryAssetTypesToScan`。选 Add，它只在 `Config/DefaultGame.ini` 里加一行。
- Blender 第一次装 Legacy 插件时，如果 `scripts/addons` 文件夹是 Blender 运行中才新建的，会报 `No module named ...`。重启 Blender 就好。
- “Visual Studio Code” 不是 “Visual Studio”：VS Code 不带 MSVC 编译器。
