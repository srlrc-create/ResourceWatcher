# 0.2：日常监控为主，资源保障为特色

## 产品定位和交互
- 默认首页就是温度和资源使用率：轻量、无需先设置预算，也不要求用户理解大模型运行原理。CPU、RAM、GPU、VRAM 使用率，CPU 封装温度，以及可获得的磁盘最高实测传感器温度。不可用显示 --，不将缓存、温度未知或单次高负载描述为故障。占用比例为实际统计口径；后续磁盘活动、趋势、资源榜单独提供详情。
- 托盘左击首页，鼠标悬停显示简短实际读数、温度；右键菜单为监控面板 / 一键优化 / 资源保障 / 独立应急入口 / 退出。正常关闭或最小化收至托盘（注册失败时不隐藏）；明确退出才卸载进程。Explorer 重启后重新注册图标。Windows 溢出区由用户选择，不改系统设置。不默认开机启动。
- 一键优化：先检查实际 RAM 余量。默认基准为机器物理内存的 10%，不少于 1 GiB（小内存机器最多四分之一），最多 4 GiB。足够时再按约 700 ms 样本检查 CPU；总体至少 90% 且具体已授权后台应用贡献至少 5 个百分点才允许请求正常退出；每个目标重新采样，下降或证据不足即略过。不盲目关闭软件，不清空备用缓存，不强杀，不禁用服务。没有预设时给出提示。当前预设选择具体 EXE，下一阶段可提供按需的资源榜和运行中应用安全选择。
- 用户明确批准的应用最多三个，独立应急只依赖日常名单，不调用传感器或引擎。日常与高级的许可名单存为两个不同 DPAPI 加密配置 daily.rw / profile.rw。应用身份、前台、权限、窗口与配置修订仍须复核；不自动迁移旧高级许可到普通优化。

## 资源保障（独立高级页）
- 大模型：Strata / Ollama / LM Studio / llama.cpp / 手动 AI，原预检机制保留。物理不可能时提出更小模型/量化、合理 RAM/VRAM 分配、上下文/并发、受支持分层等选择，不自动改变引擎。
- 游戏及普通应用：选 Game 或 App，选目标 EXE，输入 RAM、VRAM、系统安全余量；运行后仅检查剩余余量。该 EXE 同名程序即使误列许可名单也不关闭。游戏方案优先画质、纹理和分辨率，应用优先项目范围和预算调整。没有 AI 权重字段，不假设 RAM 和 VRAM 可任意互换。多进程应用的辅助程序还需要用户不要授权关闭；增加真正多应用保护组和多个可命名的可复用预设是后续需求。
- 不承诺 Windows 任意进程独占内存或显存；资源保障是容量评估和释放竞争资源，而不是硬性预留。

## 传感器路线
1. 默认原生采集：Windows CPU/RAM/commit，20s 节流、已存在且签名验证的 NVIDIA-SMI 查询显卡核心温度、GPU 使用率和显存（N/A 单字段仍可降级）；主 GPU 取首个受支持设备。Windows StorageDeviceTemperatureProperty 只读取硬件温度元数据，最多 16 个设备、只读零数据访问权、不打开文件、不读取扇区、不修改设备。显示最高有效传感器及可读设备数，不把最热传感器虚称为每个盘的统一温度。未支持、权限拒绝、休眠和旧样本显示未知。温度提供器独立后台线程，主界面高速响应；隐藏时不周期主动唤醒 GPU/磁盘，悬停或打开面板按节流更新。真正独立进程温度提供器和更严格硬件超时是下一步。
2. CPU 封装温度：Windows Win32_TemperatureProbe 的 CurrentReading 并不是通用实时 CPU 温度接口，ACPI thermal zone 不是可靠的 CPU package 温度。建议可选开源 LibreHardwareMonitor，独立最少权限、可关闭、固定版本、仅 CPU/必要硬件启用；必要时经用户确认使用官方正式签名的 PawnIO（不使用未签名 unrestricted edition，不使用 WinRing0，不设杀毒豁免、不关闭 HVCI）。核验官方源、依赖许可证、哈希签名、驱动兼容和 Defender，实际测量 CPU package / 核心温度，不猜测或将主板温度冒充 CPU。默认不绑定或安装该驱动。只有实际验证通过方可将 CPU 温度标记已支持。
3. AMD/Intel GPU 厂商只读 API、SSD/NVMe 不同控制器与休眠设备单独兼容。后续监控主板或其他传感器也独立可选。避免不必要的重型进程/驱动权限和独显唤醒。

官方文档：
- https://learn.microsoft.com/en-us/windows/win32/cimwin32prov/win32-temperatureprobe
- https://learn.microsoft.com/en-us/windows/win32/fileio/working-with-nvme-devices
- https://learn.microsoft.com/en-us/windows/win32/api/winioctl/ns-winioctl-storage_temperature_data_descriptor
- https://docs.nvidia.com/deploy/nvml-api/latest/nvml-api-reference.html
- https://github.com/LibreHardwareMonitor/LibreHardwareMonitor/releases/latest
- https://pawnio.eu/

## 版本验收
原有容量/身份/压力用例保留；新加日常 CPU/RAM 安全判断、游戏 EXE 保护、GPU N/A 与温度描述符边界、首页启动/切换、托盘关闭不退出（合成消息测试）及独立预设隔离。GPU/磁盘需分别做实际可读性测试；CPU 封装温度、AMD/Intel/其他盘兼容和真实 Windows 托盘交互仍须通过真实机器验收，不用合成截图冒充。高压力虚拟机和 8 小时稳定测试仍属发布门槛。
