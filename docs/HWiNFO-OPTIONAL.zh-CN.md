# 可选 HWiNFO 温度提供器（0.3.2 预览）

这是过渡方案，不是 ResourceWatcher 的必需依赖。软件自身仍用 Windows 原生 CPU、RAM、ACPI、磁盘、NVIDIA 数据接口；只有用户主动选择连接外部温度时才读取第三方本地输出。不会自动下载、安装、启动、修改任何驱动、注册表设置或网络服务器。不会为了获得温度提升 ResourceWatcher 的权限。

## 个人使用的一次性配置
1. 从 [HWiNFO 官网](https://www.hwinfo.com/download/) 单独获取官方版本，建议采用当前有有效 Authenticode 签名的便携 x64 版。独立下载和使用受 HWiNFO [许可](https://www.hwinfo.com/licenses/) 约束；免费个人版仅个人非商业用途。本项目不捆绑、不分发 HWiNFO 和它的驱动。运行硬件提供器及其驱动需要用户自行决定。
2. 在 HWiNFO 传感器窗口打开配置（Configure Sensors）→ HWiNFO Gadget，启用 Enable reporting to Gadget。只选择真正的 CPU Package（AMD 可选择 CPU (Tctl/Tdie)）及每块盘的 S.M.A.R.T. / Drive Temperature，勾选 Report value in Gadget。按需要选择是否记住偏好。不要开启网络 API，不需要 Shared Memory Support（因此不触发其 12 小时计时）。
3. 保持 HWiNFO 独立运行，ResourceWatcher 首页点击“连接 HWiNFO”。不需要输入传感器名称或设备路径；只有匹配严格的温度类型标签及 °C/°F 单位、有效范围的记录才显示。CPU Package 和 AMD 控制温度分别标注；磁盘按不同 SMART 传感器组去重，显示最高主温度及报告盘数，不把控制器热点虚称主温度。
4. 停止 HWiNFO、取消 Gadget 输出、点击断开、关闭 ResourceWatcher：外部温度停止显示，原生监控仍可工作。ResourceWatcher 不会退出用户单独打开的 HWiNFO，也不会自动移除其驱动。下次连接须用户主动点击。

## 安全与限制
- 只读当前用户的 `HKCU\SOFTWARE\HWiNFO64\VSB` 用户选定数据；不会读 HWiNFO 其他设置或写入任何注册表。确认同一用户/会话的 HWiNFO64.exe 仍运行、官方 REALiX 签名链（离线缓存校验）有效；不掌握独立数据源的每项真实性，外部温度只用于展示，不参与任何自动释放/安全动作。读取失败或过期显示未知，不仿造 CPU 数字。
- Gadget 机制适合个人使用，没有 Shared Memory Support 的 12 小时时间限制，且独立于 REST API。Gadget registry key 缺少每项原始采样时间戳，可能更新时不重写不变数值，因此界面明确显示「最近报告」，要求整个键近期更新；有可能保守地显示未知。不将其用于安全阈值、机器诊断或比较性能的精密数据。未来独立模块仍优先使用真正带有效性及采样时间的温度读取。
- 同一用户其他程序理论上可能修改注册表，签名进程校验不证明每条值来源，更不应把外部读数作为授权证据。无网络/REST 服务器、没有对系统 ACL 或防护政策的放宽。
- 第三方方案不等于全独立：它需要用户单独运行提供器，额外常驻开销与兼容性需要测量。长期方向：经过正规代码签名的独立只读温度辅助模块，官方 PawnIO 驱动作为独立用户选择的依赖。

参考：[HWiNFO 官网](https://www.hwinfo.com/download/)、[HWiNFO 授权](https://www.hwinfo.com/licenses/)、[Rainmeter 官方 HWiNFO Gadget 教程](https://docs.rainmeter.net/tips/hwinfo/)、[HWiNFO 作者说明 Gadget 索引](https://www.hwinfo.com/forum/threads/gadget-reporting-volatile-indices.10695/)。


0.3.2: Supports exact English and Simplified Chinese sensor labels, both degree-letter and Unicode Celsius/Fahrenheit units. If two CPU package sensors are selected, the higher reading is displayed. Disk coverage is shown explicitly; a subset is not assumed to cover every disk.

0.3.2: Temperature source menu supports explicit, signature-verified HWiNFO launch or connection to an already running provider. Disk temperatures shows cached native and external per-device readings; sources are not merged by guesswork. No provider is started automatically or configured to start at login.
