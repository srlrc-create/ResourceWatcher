# AI Resource Guard · 本地模型资源保障模式
状态：可行性评估，建议纳入可选 P1 功能；基础监控、安全释放、应急响应必须先建立。尚未实现、未扫描用户模型、未连接任何引擎或安装组件。

## 目标与产品名称
个人电脑上运行大语言模型、图像生成等本地推理时，用户希望模型权重和 KV cache 尽可能留在显存或物理内存中，避免浏览器/编辑器/后台软件逐渐抢占资源，导致 CPU offload、换页、卡顿、模型卸载或 OOM。
我们能安全做的是 **资源预算 + 加载前检查 + 使用中预警与可控释放 + 引擎协作**，而不是声称从 Windows 上硬切出一块空白 RAM/VRAM。界面名称建议「AI 资源保障」（英文 AI Resource Guard），不要叫“硬锁内存”或“保证独占”。

## 1. 可行性等级
| 目标 | 普通 Windows 桌面可行性 | 原因 |
|---|---|---|
| 用户指定模型和引擎，设置目标 RAM / VRAM、系统保底与余量 | 高 | 本地配置、系统和引擎只读采样足以做预算/preflight；这不是真正分区。 |
| 识别模型是否已加载、估计负载/变化，保护其不被我们的释放工具关闭 | 高（支持的引擎） | 引擎官方 API/CLI 可提供模型状态或估算；未知状态必须标注。受保护模型/引擎不进入动作名单。 |
| 在其他程序增加用量时及时提示并释放明确批准的应用 | 高 | 利用主项目安全释放流程；仅建议/用户触发，正常退出，不误杀下载/编辑/推理。CPU 降优先级不能释放 RAM/VRAM。 |
| 为本工具启动的指定程序提供可选内存上限 | 中，须谨慎 | Windows Job Object 可限制 job/进程 commit；不是物理 RAM 保留，也不适用于任意已运行程序/系统。超限分配失败可能造成软件崩溃/OOM。优先软通知，不进入首版默认功能。 |
| 指定任意模型始终享有且其他应用不能用 X GB 物理 RAM / VRAM | 普通桌面不保证 | Windows 内存管理、WDDM GPU 内存预算与驱动动态变化。普通第三方监控器不能替另一个任意进程预留物理页面；系统和桌面也需要资源。GPU 预留 API 是应用自身向 OS 提出的提示，不是跨进程硬隔离。 |
| 硬隔离 | 特定环境可行但非目标 | VM 静态/最小内存、厂商支持 GPU 分区/MIG 或专用物理 GPU 需要受支持的平台、硬件和管理权限；不适用普遍消费级 Windows PC，当前不部署虚拟化。 |

## 2. 接入一线引擎：先只读，后协作
- **Ollama**（优先）：用户主动指定本地服务或安装路径，已知版本后只读 GET /api/ps（官方提供已加载模型名、digest、size、size_vram、context_length 与租期）、必要时读取用户选中模型的元数据；字段为引擎报告，不假定精确实际驻留。默认不扫描、启动服务、发送聊天内容、调用云模型。后续显式授权的引擎操作可配置 context、并发及 keep_alive；keep_alive 只控制引擎保留模型，不保证 OS 物理驻留。不要在生成期间自动卸载/重载/改参数。
- **LM Studio**：用户指定已运行本地实例及版本。官方 lms load --estimate-only 支持估算 GPU/总内存（受上下文、GPU offload 等影响），lms ps --json 查询载入状态；注意 CLI 某些版本可能自动启动 LM Studio，因此默认只在用户已启用集成且实例运行/版本验证后调用，请求有短超时；不执行可能启动额外进程的探测。未来明确授权的加载设置用引擎官方能力，不绕过 guardrails。
- **llama.cpp**：用户显式指定已验证可执行文件和模型、后端、GPU 设备、本地参数。固定已测试版本；其 GPU layers/context/cache type/batch/fit 功能可协助预算。默认不修改引擎启动参数，不凭新版文档假设旧版兼容，不建议盲开 mlock。只读模型元数据不得读取训练数据、提示或对话内容；文件路径仅本地保存。后续支持其它推理引擎时采用同一能力接口。
- **通用模式**：未接入引擎也可手动输入模型名称、目标 RAM/VRAM，选择用户明确提供的目标程序，做预算/只读趋势。不能可靠归因某个模型时显示“估计/不可用”，不把无关进程自动标记为模型。

## 3. 面向普通用户的界面
入口：主面板「AI 资源保障」，默认关闭，不加载任何模型、不增设常驻服务。设置只有：
1. 引擎（Ollama / LM Studio / llama.cpp / 手动）。
2. 模型（从已授权本地引擎的可用列表选择，或自己输入）。
3. 期望的 RAM ___ GiB、VRAM ___ GiB 和可选设备；智能建议来自已知引擎估算而非精确承诺。
4. 系统保底（推荐值来自本机资源基线，不盲设一套固定数），其他已明确批准可关闭的应用（复用安全释放名单，模型及引擎默认锁定保护）。
5. [检查容量] [开启保障]。在支持实测后才提供 [按此配置启动模型]，并显示启动计划；不卸载已有模型，不启动新模型直至用户明确操作。

界面示例（纯虚构，非本机实测）：
- 目标：某模型，预计显存 8.0 GiB，系统内存 10 GiB，额外余量各 1 / 2 GiB；
- 当前可用显存 9.5 GiB，系统可用内存 15 GiB、操作系统和日常应用最低余量 5 GiB；
- 显存：预计够；系统内存：差 2 GiB（15 - 10 - 2 - 5 = -2）。建议释放已确认的可关闭应用，或缩短上下文/减并发、换较小模型，点击复测。
- 提示仅在持续不足、显存共享/卸载变化、分页压力或退出等有意义的状态变化时出现；避免频繁报警。实际引擎报告可区分模型已加载、部分 GPU、100% GPU、状态不明（不是每个引擎都有可靠字段）。

## 4. 容量模型与算法
- 需求不能只由参数规模、文件大小或量化位数推断。估算权重、上下文 KV cache、并发请求、激活/计算缓冲、运行时/驱动开销及 多模态。实际 engine estimator 优先，未知给范围/置信度；未经验证的模型不声称精确。
- RAM：总物理、可用物理（包含可回收 standby）、系统 commit/limit、近期压力；可用并非当前闲置的唯一指标。GPU：区分独立显存、共享系统内存和设备预算；集显共享不重复相加，多 GPU 按实际设备 UUID/LUID 等本地身份核验。NVML/其他厂商接口可提供设备级数据但 WDDM 中某些进程级 VRAM 字段不可用；DXGI QueryVideoMemoryInfo 的 budget/current usage 是调用进程口径，不拿 ResourceWatcher 自己的数据冒充引擎。
- 预算概念：已加载模型（可核验状态）只计算其尚需增长的额外空间 = max(0,目标总需求-当前已核验占用)；未加载按完整计划需求；未可靠核验的状态不扣减。然后要求当前实际可用量 >= 额外需求 + 模型余量 + 系统安全保底。两类内存分别判断（共享 UMA 用统一物理预算，不双算）。
- 三态：足够（当前证据支持、非硬保证）/ 不足（列出可执行措施）/ 未知（指标或引擎未知，拒绝自动保证）。即使瞬时通过，重新验证加载前的可用量；不要启动占满系统或挤掉其他正在运行模型。预算不能凭空新增容量。
- 运行中：低频、独立采样，持续 10–20s 低于目标触发建议；停止/关闭模式时取消监控与预警，不占资源。内存保护意图永远不会降低系统优先级/提高模型到实时，不用自身分配巨大内存/显存占位然后转让给模型，这是反效果且有竞态。
- 用户可能希望让其他软件“不不断膨胀”：提供可选应用预算和提醒；首版不强行限内存。未来只对用户明确选择并由自身启动的测试/应用尝试 Job Object 的 commit 通知（或高级硬上限，明确崩溃风险、可逆配置、实际 Windows 支持测试）；不对系统服务、既有浏览器进程树、编辑器、后台下载自动施加。不得注入引擎、修改驱动、VirtualLock/锁页大内存、全局清 standby、关 pagefile、强杀、强行卸载模型或占满显存。硬上限不是预留给其他进程的内存，更不是显存分区。

## 5. 研发顺序和验收
- **A (基础护航)**：手动配置目标 + 本地 RAM/VRAM（可信源）+ 容量状态 + 低频预警 + 模型引擎防误释放，复用现有安全释放预设。配置不影响主软件轻量核心。不限未知设备，默认无引擎或驱动。
- **B (引擎集成)**：Ollama / LM Studio 只读状态和估算，版本/返回字段限制与超时，未安装/服务关/远程/未授权时不探测；使用同样注入测试数据跑主验收。llama.cpp 固定版本后适配。
- **C (显式协作)**：用户确认启动配置、上下文、GPU layers、KV 类型/并发/keep-alive 等，必要时建议调整指标；引擎拒绝/失败、其他资源竞争时如实显示，不无声 offload 或更改已运行模型。至少三种普通消费 GPU/UMA 设备和不同 Windows 版本验证后才称支持。
- 测试：合成预算不足/未知/已载入不双计算/多 GPU 与 UMA/并发增长/引擎离线/超时/设备权限；同一组文本用控制 VM 的合成本地模拟与用户授权模型测实际 token/s、page faults、RAM/显存变化、是否 CPU offload、误报警率、前后台本工具自己资源增长。测试时不采集对话或个人模型，不强制运行真实超载；VM 使用有限压力负载并自动撤销。目标：基础功能驻留不变，AI 关闭时零轮询；AI 开启也不拖慢应急入口。 
- 核心指标是“不足时提前知道，并能在用户授权下缓解”，不是对任何系统、任何模型保证全显存。发行说明区分预算估算、引擎自报和操作系统实测能力。

## 官方资料
- Windows 工作集最小/最大不保证驻留：https://learn.microsoft.com/en-us/windows/win32/api/memoryapi/nf-memoryapi-setprocessworkingsetsize
- Windows VirtualLock 资源压力与限制：https://learn.microsoft.com/en-us/windows/desktop/api/memoryapi/nf-memoryapi-virtuallock
- Windows Job Object commit 上限/超限：https://learn.microsoft.com/en-us/windows/win32/api/winnt/ns-winnt-jobobject_extended_limit_information ，通知：https://learn.microsoft.com/en-us/windows/win32/api/winnt/ns-winnt-jobobject_notification_limit_information
- DXGI 预算/预留提示：https://learn.microsoft.com/windows/win32/api/dxgi1_4/ns-dxgi1_4-dxgi_query_video_memory_info ，https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_4/nf-dxgi1_4-idxgiadapter3-setvideomemoryreservation
- NVIDIA NVML WDDM 进程数据限制：https://docs.nvidia.com/deploy/nvml-api/latest/api/group__nvmlDeviceQueries.html ，GPU 分区支持：https://docs.nvidia.com/datacenter/tesla/mig-user-guide/latest/supported-gpus.html
- Hyper-V 真实 VM 内存分配/限制：https://learn.microsoft.com/windows-server/virtualization/hyper-v/dynamic-memory ，GPU 分区：https://learn.microsoft.com/windows-server/virtualization/hyper-v/gpu-partitioning
- Ollama 模型状态：https://docs.ollama.com/api/ps ，https://docs.ollama.com/context-length ，https://docs.ollama.com/faq
- LM Studio：https://lmstudio.ai/docs/cli/local-models/load ，https://lmstudio.ai/docs/cli/local-models/ps ，https://lmstudio.ai/docs/app/advanced/per-model
- llama.cpp：https://github.com/ggml-org/llama.cpp/blob/master/tools/cli/README.md ，https://github.com/ggml-org/llama.cpp/blob/master/docs/multi-gpu.md

## 6. Strata / 35B MoE：资源保障的重点用例（补充）
- 上游 Niko1221/Strata 的官方模型指南列出 Qwen3.6-35B-A3B，约 35B 总参数、每 token 约 3B 激活；UD-Q4_K_XL 文件约 22.9 GB，系统 RAM 规划为 32 GB。此数值不是 8 GB 显存机器一定顺畅的保证。实际 GPU/CPU 专家分布、host expert arena、上下文、并发和系统剩余物理 RAM 才决定是否适合。上游明确指出余量不足可能在启动后失败，而部分其他模型低 RAM 模式会走 SSD/文件缓存，速度会明显下降。不要泛化一套 35B 配置，也不能只用“模型文件 - VRAM”算内存。
- 首选引擎只读协作：用户指定已安装版本与本地服务，核验该版本官方 `strata launch --plan`（规划，不下载/更改）、`strata status --json` 或 `monitor --once --json` 的结构化字段；默认只读已授权 endpoint 的最少状态、设备与吞吐字段，超时/拒绝/不支持则降级手动模式。不得连接任意网络地址，不读取原始请求、提示词、输出、日志或配置秘密，不自动启动/卸载/安装/下载任何模型。新 API 与旧版本能力差异须实测；避免访问信息过多的请求监视接口。
- 使用中观察三条信号：模型引擎自报 GPU/RAM 放置及 decode token/s（如可用），系统物理内存/commit 和硬缺页磁盘读取趋势，独立 GPU 显存与共享内存。显示“可能受内存压力影响”的相关性而非断言；硬缺页包括文件映射读取而非全是 pagefile，某些架构正常就从 SSD 流式读表，启动时磁盘读取也正常。绝不把所有磁盘 I/O 判作交换；没有引擎证据时如实标注无法归因。
- 对比两类典型场景：① 8 GiB VRAM + 32 GiB RAM、合适的 35B 量化、固定上下文与并发；② 相同配置但另一测试应用持续增长；观察持续 decode tokens/s 的中位数、较慢分位数、首 token 和模型加载时间（分别度量）、可用内存、硬缺页与磁盘读取。通过一键正常关闭明确批准的合成负载后再比较；不得承诺任何 token/s 提升，硬件支持和实际物理驻留必须由受控测试证明。用户未提供具体机器、模型文件或引擎版本，不假设实测。
- 产品名称仍 AI 资源保障（可选模式），优先支持 Strata、Ollama、LM Studio；具备某个引擎自己的保留/最小可用显存参数时只建议/协作官方设置，不把它当系统硬隔离。普通用户可通过简单预算与一键释放减少竞争；不新增任何常驻守护进程。
- 原始资料：[Strata 模型和 RAM 规划](https://github.com/Niko1221/Strata/blob/main/docs/MODELS.md)、[35B 模型引擎指南](https://github.com/Niko1221/Strata/blob/main/docs/QWEN36.md)、[Terminal 只读状态命令](https://github.com/Niko1221/Strata/blob/main/docs/TERMINAL_QUICKSTART.md)、[Telemetry 字段](https://github.com/Niko1221/Strata/blob/main/docs/TERMINAL_TELEMETRY_FIELDS.md)、[Microsoft 硬缺页计数说明](https://learn.microsoft.com/en-au/troubleshoot/windows-client/performance/how-to-determine-the-appropriate-page-file-size-for-64-bit-versions-of-windows)。

## 7. 硬件物理容量本来不足（新增优先场景）
* 先计算全驻留理论上限：独立 GPU 的可用容量上限 + RAM 的物理容量减安全保底，分别校验计划 GPU/RAM 分配。只对明确选择的设备计数，UMA 不重复加。模型权重估计已大于上限或任一分区计划超过物理容量时，显示「容量不足，释放无法解决」，不关闭其他应用。若模型已加载只检查剩余增长/安全余量，不重复扣减。
* 若当前可用不足但物理容量足够，才执行已批准的正常退出预设并复测；不凭空增加容量，不禁用分页文件。显存不可验证标为未知，不能冒充通过。
* 针对容量不足：速度优先建议适合硬件的更小模型/更低量化和较短上下文/较低并发（仅在权重本来能容纳且缓冲占比大时缩短上下文有实效）；质量优先若引擎明确支持，允许主动分层到 RAM/SSD/专家缓存，提示预期减速和磁盘 I/O，这是引擎功能不是系统换页。推理引擎/具体版本支持与效果实测后才提供自动应用，绝不自动下载、删模型或更改用户质量设置。
* P0 原型首先实现手动 RAM/VRAM/模型全驻留权重预算、物理上限 vs 暂时竞争 vs 未知、一键预检与已批准安全释放。计划不符时输出具体原因和可选方案；支持 NVIDIA 官方已安装 nvidia-smi 只读、明确用户触发、签名验证，其他设备初期未知。独立应急无需引擎/传感器，优先保证可响应。初期不承诺任何指定模型全内存驻留、token/s 提升或成熟稳定发布，须通过压力/硬件验收。
