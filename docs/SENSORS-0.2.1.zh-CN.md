# 0.2.1 传感器路线：真实读数与权限边界

## 当前已实现（普通权限）
- Windows PDH `Thermal Zone Information(*)\Temperature`：只读 ACPI 平台热区，开尔文转换为摄氏度，最多 64 个有效计数器项，状态与数值范围校验。热区与 CPU package 严格区分，首页、托盘显示“ACPI 热区（非 CPU 封装）”，CPU 精确温度无可靠源时显示 --。15 秒节流，最久 45 秒有效缓存，窗口隐藏时只在用户悬停/主动打开请求。不会安装或要求提权。
- 存储：优先 Windows StorageDeviceTemperatureProperty；缺失才尝试 Windows 标准 NVMe SMART/Health 信息日志的 composite 温度元数据。验证结构版本、类型、长度、偏移、边界与开尔文值。禁止读扇区、文件、序列号、原始用户数据，禁止写盘、厂商命令和驱动提权。某些 SATA/RAID/USB 控制器仍不支持查询，显示实际可读数量。
- 显卡仍用本机签名验证的 NVIDIA-SMI 只读查询，不能读取时显示 --。原生主程序、独立应急入口始终使用正常用户权限，不新增驱动、不改 Windows 安全策略。

## CPU package 与更完整的磁盘温度：正式增强模块（尚未发布）
前期对实际机器的测试表明，经过验证的官方 PawnIO 2.2.0 和 LibreHardwareMonitor 0.9.6 可以读取真实 CPU package 与两块磁盘，但普通用户权限不能获得这些传感器。官方签名的 PawnIOUtil 是通用硬件调试解释器，并非有限的温度服务，不应将其暴露给普通进程。LHM 官方 0.9.6 的 exe 与库没有 Windows Authenticode 数字签名，不能假装已签名。禁止把签名系统工具当成启动未签名管理员代码的包装器。

推荐：已获公众信任的项目代码签名 + 单独、最小权限、可选的温度提供器。先完成可验证构建与审计，再发布增强版：
1. 主进程不提权。增强读取器由用户单独选择启用，有明确发布者、资源路径、用途、关闭方式及权限说明；只接受验证为可信发布者的 Authenticode 二进制，不接受任意路径或可编辑命令。
2. 安装位置必须具备受保护访问控制，签名验证和依赖固定哈希，拒绝可重解析路径、用户可写依赖、未经核准更新或签名不匹配。使用官方已签名驱动及受支持只读接口；不将所有用户加入驱动访问范围，不使用非受限驱动、WinRing0、Defender 排除项、HVCI 修改或非官方驱动。
3. 提权读取器只读取 CPU 封装/核心温度和所需存储温度，不操作任何进程、用户文件、频率、风扇、超频或电源设定。只推送固定有界数字、来源类型与时间戳；无任意命令回调。通信采用本会话随机命名的本地单向管道，校验同一用户 ACL、对端进程身份、长度/数值边界，连接断开立即停止正常采集。读取失败、超时、签名不可信、来源过期都降级为未知，不影响主面板。应急入口完全不依赖它。
4. 发布前验证真实机器 CPU package 及核心温度、磁盘 composite / 最高热点区别、不同 Intel/AMD 家族、权限拒绝、损坏/过期报文、进程异常退出、长时间常驻资源和高负载。不把一次测试的数值当现在的温度。

### 开源代码签名路线
- [SignPath Foundation](https://signpath.org/) 为符合条件的开源项目提供免费代码签名，须满足 [条件](https://signpath.org/terms)：主动维护、正式发布、已有可验证声誉，提交仓库、自动化构建来源、MFA、审批与隐私/卸载政策。新项目不保证获批；未经项目所有者同意，不提交申请或声称已获签名。可准备审查和可复现 CI。
- 商业替代是 [Microsoft Artifact Signing](https://learn.microsoft.com/en-us/azure/artifact-signing/quickstart)，需要符合区域/身份资格、付费订阅、经验证的公信身份；未获用户同意不购买或提交身份信息。代码签名不证明绝对无风险，也不保证所有 SmartScreen/反作弊兼容。
- 任何可选第三方独立传感器工具应先核实发布签名、驱动安全、用户许可及资源开销。禁止捆绑未获授权的专有程序、绕过共享内存时间限制或以它们代替默认开源实现。

官方资料：
- https://learn.microsoft.com/en-us/windows-hardware/design/device-experiences/design-guide
- https://learn.microsoft.com/en-us/windows-hardware/drivers/devtest/pwrtest-thermal-scenario
- https://learn.microsoft.com/en-us/windows/win32/fileio/working-with-nvme-devices
- https://learn.microsoft.com/en-us/windows/win32/cimwin32prov/win32-temperatureprobe
- https://github.com/namazso/PawnIO.Setup/releases/tag/2.2.0
- https://github.com/LibreHardwareMonitor/LibreHardwareMonitor/releases/tag/v0.9.6

## 0.2.1 测试依据
29 项核心测试通过；真实硬件读取到一条 ACPI 热区、NVIDIA GPU 温度与利用率、两块磁盘中的一块原生可读；界面测试确认热区不冒充 CPU package。原生驱动接口读取的兼容性受设备和 OS 限制，不宣称已实现精确 CPU 封装温度。