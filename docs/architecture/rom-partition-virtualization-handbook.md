# ZeroDroid ROM 全分区解析、虚拟化适配与 Guest 启动工程手册

> 状态：架构/实现规格。本文描述目标处理链和验收要求，不代表仓库已经实现所有解析器、VMM、Guest 驱动或 Android 启动功能。任何“可启动”结论必须由指定 Host、Guest ROM、Kernel、Backend 和配置组合的真实测试证据支持。

## 1. 总体目标与边界

ZeroDroid 不是 ZIP 解压器，也不是把 `system.img` 挂到 Android App 的工具。目标是把来源不同、Android 版本不同、分区布局不同的固件，转换成可验证的 Guest Boot Bundle，并交给真实虚拟化后端。

处理分为四层：

1. **容器/镜像层**：Factory ZIP、OTA ZIP、payload.bin、sparse、super、GPT、boot image、文件系统、AVB。
2. **Android 系统层**：分区角色、Kernel/GKI、ramdisk、fstab、init、SELinux、VINTF、HAL、ABI、加密和 OTA 状态。
3. **虚拟硬件层**：CPU/vCPU、RAM、MMU、IRQ、timer、块设备、Binder、console、网络、输入、显示、音频、GPU、vsock。
4. **兼容适配层**：将原厂物理 SoC/板级依赖映射到 ZeroDroid 虚拟 SoC；不能映射的硬件功能明确标记为 unsupported。

必须区分：
- **A1 shared-kernel container**：共享 Host Kernel 的容器/用户态兼容环境，不是独立 Guest Kernel VM。
- **A2-HW**：独立 Guest Kernel，使用设备实际授权的 AVF/KVM 硬件后端。
- **A2-SW**：独立 Guest Kernel，使用独立实现的 CPU 执行/翻译、MMU、异常、中断、定时器和设备模型。不是 QEMU。
- **AVF/Microdroid**：AVF 提供受支持的 pVM 生命周期与执行环境；Microdroid 是轻量 Android Guest，不等同完整 GSI Android Framework。

生产核心不得依赖 QEMU/AEmulator。QEMU/Cuttlefish/Goldfish 仅可作外部差分测试、协议和设备行为参考。Binder Hook、Socket RPC、PROOT、Anbox/Waydroid 都不能替代 CPU/VMM/Guest Kernel。

## 2. 输入来源分类

| 输入类型 | 常见内容 | 解析重点 | 能否直接启动完整 Android |
|---|---|---|---|
| 单独 GSI system.img | 通常只有通用 system 分区 | SDK/ABI、文件系统、system 内容、Treble/VINTF 要求 | 否。还需要 Kernel、ramdisk、Vendor/HAL、分区布局、启动配置和虚拟硬件 |
| Factory/Firmware ZIP | boot、vendor_boot、super、vbmeta、dtbo、固件分区等 | 归档安全、分区清单、slot、固件依赖 | 取决于是否提供完整启动工件且完成虚拟化适配 |
| Full OTA ZIP | payload 或完整分区更新数据 | OTA metadata、目标分区、签名、payload operation | 不一定；必须重建出目标分区并补齐 Guest 启动工件 |
| Incremental OTA | 基于 source build 的差分块/操作 | source fingerprint、源分区校验、operation 依赖 | 不能当成完整 ROM；需要匹配源版本并应用差分 |
| LineageOS ROM ZIP | system/vendor/boot 或安装器脚本、设备专属文件 | 设备代号、安装器逻辑、firmware/vendor 要求 | 依赖匹配的设备 Vendor/Kernel；安装器脚本不能直接在 Host 执行 |
| AOSP/Cuttlefish Guest artifacts | 面向虚拟设备构建的 system/kernel/vendor/设备配置 | 虚拟板级 profile、启动参数、设备协议 | 通常更适合作为虚拟机开发基线，但仍需确认 artifact 完整性 |
| Microdroid payload | Microdroid kernel/ramdisk/payload 配置 | AVF API、pvmfw、签名、VM 配置 | 是轻量 pVM 用例，不是完整 GSI 桌面系统 |

GSI 是面向 Treble 设备测试的通用 system image，不是整台手机固件，也不是完整 VM 磁盘。AOSP 当前 GSI 配置文档指出其支持 Treble/HIDL/AIDL，GSI 文件系统为 ext4，并存在 CPU 架构/位数变体。见 https://source.android.com/docs/core/tests/vts/gsi 。

## 3. Android 分区完整地图

分区名称、是否存在、是否物理/逻辑、是否带 slot 都由设备/构建决定。下表是识别字典，不是所有设备都必须具备的固定分区表。

### 3.1 系统与 Framework 分区

| 分区 | 内容与用途 | ZeroDroid 处理 |
|---|---|---|
| `system` | Android Framework、ART、系统服务、系统库、系统应用、系统配置 | 识别 SDK/ABI/Framework；保留只读 backing；生成分区清单 |
| `system_ext` | OEM 扩展的系统资源、模块、系统组件 | 检查对 system 的版本/API/服务依赖 |
| `product` | 产品级应用、资源、Overlay、产品配置 | 分析 product FCM、权限、init 配置、应用依赖 |
| `vendor` | Vendor HAL、厂商库、设备服务、硬件配置、固件接口 | 分析 VINTF、HAL、ELF ABI、设备节点、驱动和真实 SoC 依赖；不能盲目照搬 |
| `odm` | ODM/板级定制、服务、配置、模块、HAL 扩展 | 抽取 board-specific 依赖，映射到虚拟设备或标记不支持 |
| `system_dlkm` | GKI 相关内核模块 | 校验 Kernel release、符号版本、模块依赖和签名策略 |
| `vendor_dlkm` | Vendor Kernel modules、modules.load、modprobe 配置 | 只加载与 Guest Kernel ABI/虚拟设备匹配的模块 |
| `odm_dlkm` | ODM/板级 Kernel modules | 同上，通常不能直接在通用虚拟板加载 |

Treble 将通用 system 与硬件相关 vendor 分离，VINTF 是二者间的版本化接口。system_ext/product 也有各自的 Framework Compatibility Matrix 要求。不要仅按 Android 版本号判断 Vendor 可用性。

### 3.2 启动分区

| 分区 | 内容 | 作用 | 适配规则 |
|---|---|---|---|
| `boot` | Kernel；旧布局可能含 generic ramdisk；boot image header/cmdline | 启动 Kernel | 解析 header 版本、kernel、ramdisk、cmdline；不要假设每个 boot.img 都含 ramdisk |
| `init_boot` | generic ramdisk | Android 13 新设备常见；升级设备可能仍使用旧布局 | 与 boot/vendor_boot 组合解析，不能把它当 Kernel |
| `vendor_boot` | vendor ramdisk、DTB、vendor ramdisk fragments/table、启动模块 | 提供厂商启动资源 | 解析 fragment 类型/顺序/board ID，过滤物理硬件依赖 |
| `recovery` | recovery kernel/ramdisk/工具 | 恢复、OTA、修复环境 | 单独建立 Recovery profile；不是所有设备都需要独立 recovery 分区 |
| `dtb` | Device Tree Blob | 描述 SoC/板级设备资源 | 解析成物理硬件 inventory；最终为虚拟板生成自己的 DTB |
| `dtbo` | Device Tree Overlay 表与 overlay blob | 在基础 DT 上增加/修改板级节点 | 校验 overlay 匹配条件；不能把真实手机 DTBO 直接套在虚拟板 |
| `vbmeta` | AVB header、descriptor、签名、rollback index、chain descriptor | Verified Boot 顶层元数据 | 建立验证图，校验 hash/hashtree/chain 和签名状态 |
| `vbmeta_system` | system 相关 AVB chain metadata（若设备使用） | 委托验证 system 类分区 | 解析 chained vbmeta 关系 |
| `vbmeta_vendor` | vendor 相关 AVB chain metadata（若设备使用） | 委托验证 vendor 类分区 | 同上 |

Boot image header 必须按真实 header version 解析。AOSP 文档列出 Android 8 及以前常见 v0、Android 9 v1、Android 10 v2、Android 11 v3、Android 12/13 可使用 v3/v4。Android 11 GKI 布局引入 vendor_boot；Android 12 支持多个 vendor ramdisk fragments；Android 13 新设备通常将 generic ramdisk 放入 init_boot，但升级设备不一定改变原布局。

### 3.3 容器、动态分区和数据分区

| 分区/对象 | 内容 | 用途 | Guest 处理 |
|---|---|---|---|
| `super` | LP Metadata、partition group、logical partition、extent、block device layout | 动态分区容器，不是普通文件系统 | 用 liblp 解析 metadata；重建 system/vendor/product 等逻辑块设备 |
| `userdata`/`data` | 用户应用、账户、设置、应用数据 | Guest 持久化数据 | 每 VM 新建独立 userdata；原始宿主 userdata 绝不直接复用 |
| `metadata` | metadata encryption、存储/加密状态及相关元数据 | 加密与系统存储状态 | 每 VM 独立生成；与虚拟 KeyMint/Keymaster 等协同 |
| `misc` | Bootloader Control Block、Recovery/OTA 控制信息等 | 启动控制状态 | Guest 私有虚拟启动控制块 |
| `cache` | 传统缓存/OTA 临时数据 | 旧设备用途 | 按实际布局识别；现代系统通常不要求独立 cache |
| Virtual A/B COW | Android snapshot COW 数据 | OTA 更新、回滚和 merge | 作为 Guest 自己的更新快照层，不与 VM 的普通 CoW overlay 混淆 |

动态分区由 super metadata 描述，first-stage init 通过 dm-linear 建立逻辑块设备。boot、dtbo、vbmeta 等 Bootloader 需要直接读取的分区必须保持在可直接访问的物理分区中。Virtual A/B 的 snapshot COW 与 ZeroDroid 的 VM 写时复制 overlay 是两个不同层次。

### 3.4 OEM/SoC 专属固件分区

可能出现的名称：`xbl`、`abl`、`sbl`、`lk`、`uboot`、`tz`、`hyp`、`devcfg`、`keymaster`、`modem`、`NON-HLOS`、`dsp`、`adsp`、`cdsp`、`bluetooth`、`persist`、`efs`、`frp`、`pvmfw`。

这些分区不是通用 Android Guest 磁盘的固定组成：
- XBL/ABL/SBL/LK/U-Boot 属于真实设备启动链；Guest 使用自己的虚拟启动入口/boot protocol。
- TZ/TEE/Keymaster 等可能绑定宿主硬件信任根；不能把宿主安全服务当成 Guest 私有安全硬件。
- Modem/DSP/蓝牙固件只有在实现对应虚拟设备与协议时才有用途。
- persist/EFS 可能含校准或设备身份数据；不得把宿主身份、校准或私密数据注入 Guest。
- pvmfw 是 AVF Protected VM 启动链组件，不是普通 GSI 的替代 Kernel。

## 4. 容器和镜像格式 Pipeline

推荐流程：

```text
SAF URI
 -> private immutable import copy
 -> SHA-256 + file size + source provenance
 -> magic/format probe
 -> safe archive listing/extraction
 -> OTA metadata/payload parsing
 -> sparse expansion (streaming)
 -> GPT / super LP metadata parsing
 -> logical partition reconstruction
 -> filesystem probe and metadata scan
 -> boot/vendor_boot/init_boot/recovery parsing
 -> DTB/DTBO parsing
 -> AVB/vbmeta graph verification
 -> VINTF/SELinux/ELF/Kernel compatibility analysis
 -> Guest Boot Bundle generation
```

### 4.1 ZIP/Factory/OTA

- 使用 libziparchive/libarchive 读取归档；先列目录再提取。
- 拒绝绝对路径、路径穿越、危险符号链接、重复冲突路径和超出配额的解压量。
- 不执行 ROM 中的 shell、update-binary 或 updater-script。
- 识别 OTA metadata、payload properties、源/目标 fingerprint、分区 operation 和签名信息。
- 增量 OTA 必须匹配 source build/源分区校验；没有源版本时标记 NEEDS_SOURCE_OTA_BASE，不能假装已得到完整镜像。
- payload operation 支持 COPY、REPLACE、BROTLI/BZIP 等具体操作时，按 payload manifest 与实际版本实现；未知 operation 必须明确失败。
- 保存原始 OTA 和每个重建分区的 hash、size、来源 operation 记录。

### 4.2 Sparse

- 识别 Android sparse magic/header/chunk。
- 支持 RAW、FILL、DONT_CARE、CRC32 chunk。
- 提供 stream reader，避免一次性把巨大 raw image 全部载入内存。
- 检查 chunk 数量、块数、总展开尺寸、offset 溢出和截断。
- 展开结果记录原始 sparse hash、raw hash、block size、total blocks。
- DONT_CARE 区域的语义必须保留；不能随意把它们解释成真实的零写入或有效数据。

### 4.3 super / liblp

读取：
- LP geometry；
- primary/backup metadata slots；
- metadata header/checksum；
- partition descriptors；
- partition groups；
- block devices；
- extents；
- slot suffix 和 metadata slot。

生成 `PartitionGraph`，记录每个 logical partition 的 block range、extent source、size、group、slot、attributes。需要与 AOSP lpdump/lpunpack/lpmake 结果进行差分测试。

运行方式有两种：
1. **保留 super 语义**：将 super 作为 Guest 块设备，Guest first-stage init/liblp/dm-linear 创建逻辑分区。更接近真实 Android 启动行为。
2. **预解析映射**：Host 解析 LP metadata，分别提供 system/vendor/product 等逻辑块设备，并生成经过验证的 Guest fstab/启动配置。需要显式适配 Guest init，不可宣称与原机启动路径完全相同。

优先实现方式 1；方式 2 可用于受控兼容 profile。

### 4.4 文件系统

支持独立 probe/read/extract/verify/build API：
- EXT4：superblock、group descriptors、inode、extent、journal、xattr、SELinux label。
- EROFS：superblock、feature flags、compression、inode、directory、xattr、chunk/cluster layout。
- F2FS：superblock、checkpoint、segment、node/data、feature flags、encryption metadata。
- 对只读系统 backing 保持 immutable。
- 文件系统用户态解析与 Host mount 权限分离；普通 APK 不保证有 mount 权限。
- rebuild 必须复现 filesystem features、block size、compression、UUID/label、SELinux xattr 等必要元数据，并进行 AOSP 工具差分验证。

## 5. Boot Image、Kernel、DTB 与 Ramdisk

### 5.1 Boot image parser

输入：boot.img、vendor_boot.img、init_boot.img、recovery.img。
输出：
- Header version、page size、image sizes；
- Kernel payload；
- Generic ramdisk；
- Vendor ramdisk fragments 与 fragment table；
- DTB；
- bootconfig；
- cmdline；
- boot signature/相关元数据；
- unpack manifest。

以 AOSP `system/tools/mkbootimg` 的 `unpack_bootimg.py` 和 bootimg header 定义作为参考测试 oracle。不能用固定偏移解析所有版本。

### 5.2 Kernel/GKI 兼容性

需要核对：
- CPU 架构和 ABI；
- Kernel release/version；
- GKI branch、ACK/KMI；
- kernel config；
- required built-in drivers；
- module vermagic、symbol CRC、签名策略；
- page size；
- Binder driver；
- dm-linear、dm-verity、snapshot；
- EXT4/EROFS/F2FS；
- VirtIO transport、virtio-blk、console、net、input、GPU；
- interrupt controller、timer、PSCI/CPU bring-up。

原厂 Kernel 可能硬编码 SoC、GIC、IOMMU、时钟、DMA、物理地址和设备驱动。不能把某台手机的 Image 当成通用 ARM64 VM Kernel。优先构建 ZeroDroid 自己的 ARM64 virtual-board Guest Kernel/GKI profile，并明确列出支持的设备模型。

### 5.3 DTB/DTBO

原厂 DTB/DTBO 主要用于识别硬件：
- CPU topology；
- GIC/interrupt；
- timer；
- UART；
- memory regions；
- IOMMU/DMA；
- PCIe/USB/UFS；
- GPU/display；
- clocks/resets/power domains；
- reserved memory。

将其转换为 PhysicalHardwareInventory，再由 VirtualBoardProfile 生成 Guest DTB。虚拟 DTB 只能声明真实 VMM 提供的设备、地址、中断和内存范围。原厂 DTBO 不可直接叠加到虚拟 DTB。

### 5.4 Ramdisk / init / fstab

解析：
- first-stage init；
- init rc；
- fstab；
- ueventd rules；
- modules.load；
- module load order；
- SELinux policy；
- property files；
- bootconfig/cmdline；
- recovery resources。

适配重点：
- 分区名称、slotselect、logical、first_stage_mount；
- dm-linear/dm-verity/snapshot 依赖；
- 真实设备节点与虚拟设备节点；
- fs_mgr flags；
- init service 的硬件依赖；
- module load 路径；
- SELinux domain/type 与 Guest 虚拟设备节点权限。

不能通过全局关闭 SELinux 或任意删除 init 服务来掩盖适配问题。应生成 profile-specific patch/overlay，记录每项变更的原因、输入 hash、输出 hash 和回归测试。

## 6. AVB / dm-verity / 加密

### 6.1 AVB

AVB 不是单个 vbmeta.img 文件，而是一张验证依赖图：
- vbmeta header 和签名；
- hash descriptor；
- hashtree descriptor；
- chained vbmeta；
- rollback index/location；
- partition name、salt、root digest、tree offset/size。

ZeroDroid 需要：
1. 保留原始镜像和签名数据；
2. 使用 avbtool/libavb 检查 descriptor、签名和 hashtree；
3. 记录验证结果与验证密钥身份；
4. 为 Guest Bootloader/Guest profile 定义明确的信任策略；
5. 若构建修改后的 Guest 镜像，使用独立、明确标识的 Guest 测试密钥建立新的 AVB 链，并保留原始 provenance；
6. 不把“关闭验证/清空 vbmeta”作为默认兼容方案，也不伪造原厂签名或宿主 attestation。

### 6.2 dm-verity

system/vendor 等只读分区可能使用 hashtree。Guest Kernel 必须具备 device-mapper/verity 支持，Guest 启动参数、vbmeta root digest、salt、tree offset 和 backing block layout 必须一致。否则 first-stage mount 可能失败或运行时读到 EIO。

### 6.3 userdata 加密

FBE/metadata encryption 可能依赖 KeyMint/Keymaster、Gatekeeper、Weaver、TEE、RPMB/安全存储和用户凭据。原厂 userdata 镜像不能简单复制到 VM 后期望自动解密。

ZeroDroid 应：
- 为每个 VM 创建独立 userdata；
- 采用 Guest 自己的密钥/KeyMint/安全服务实现；
- 记录加密模式、fstab flags、metadata encryption 依赖；
- 在尚未实现 Guest KeyMint/Gatekeeper 的阶段，明确标记受限 profile；
- 不读取、继承或导出宿主真实密钥、凭据、身份数据。

## 7. Vendor / HAL / VINTF 适配

必须扫描：
- `/vendor/etc/vintf/manifest.xml`；
- system/system_ext/product compatibility matrix；
- HIDL/AIDL HAL versions；
- service instance names；
- vendor service rc；
- ELF class、ABI、DT_NEEDED、symbol versions；
- linker namespace 配置；
- HAL 所需设备节点/ioctl；
- gralloc/mapper/composer、audio、camera、power、thermal、sensor、GNSS、Bluetooth、USB、KeyMint、Gatekeeper。

按能力划分：
- **可虚拟化**：块设备、console、网络、输入、RTC、vsock。
- **需专用协议/桥接**：显示/GPU、音频、相机、USB、蓝牙。
- **安全硬件专属**：KeyMint/TEE/Weaver 等，必须使用 Guest 私有安全模型。
- **物理硬件专属**：原机 SoC 驱动、真实传感器、基带、板级电源管理等，默认不支持直接复用。

Graphics 特别需要检查 mapper/allocator/composer ABI、buffer format/modifier、stride/plane、metadata、native_handle/FD、sync fence、DMA-BUF、BufferQueue。FD 传递不等于零拷贝，Guest/Host gralloc ABI 不一致会导致黑屏、崩溃或 buffer corruption。

## 8. Guest 磁盘与 CoW 设计

每个 VM 使用独立虚拟磁盘映射：

| Guest 块设备 | backing | 默认策略 |
|---|---|---|
| boot bundle | 经过验证的 kernel/ramdisk/dtb/config artifact | immutable |
| super/system/vendor/product/system_ext/odm | 导入的逻辑分区 backing | read-only + 可选 per-VM overlay |
| vendor_dlkm/system_dlkm/odm_dlkm | 对应模块分区 | read-only |
| userdata | 每 VM 独立创建 | read-write |
| metadata | 每 VM 独立创建 | read-write |
| misc/boot-control | 每 VM 独立虚拟状态 | read-write |
| OTA snapshot COW | Guest update engine 创建 | 独立 snapshot lifecycle |
| VM runtime COW | ZeroDroid VM instance 创建 | 与 Android Virtual A/B snapshot 分开 |

CoW 层应有 block map、generation、journal/atomic metadata update、quota、discard、fsync、crash recovery、checksum 和 compaction。只读 backing 不允许被 Guest 直接修改。每 VM 的写入互不共享，避免跨实例数据污染。

## 9. Guest Boot Bundle

RomAnalyzer 不直接把原始 ROM 交给 VMM，而是输出带 schema 版本的 Boot Bundle：

```text
GuestBootBundle/
  manifest.json
  provenance/
    source.json
    hashes.json
    source-lock.json
  boot/
    kernel
    initrd/
    vendor-ramdisk/
    dtb
    bootconfig
    cmdline.txt
  partitions/
    super.img
    system.img
    vendor.img
    product.img
    system_ext.img
    odm.img
    *_dlkm.img
  security/
    avb-report.json
    dm-verity-report.json
    selinux-report.json
  compatibility/
    vintf-report.json
    hal-inventory.json
    elf-abi-report.json
    hardware-dependency-report.json
  profile/
    virtual-board.json
    guest-profile.json
    fstab
    device-manifest.json
  storage/
    userdata-template.img
    metadata-template.img
```

可选文件不应伪造为空文件。manifest 必须明确每项为 PRESENT、ABSENT、NOT_REQUIRED、GENERATED、UNSUPPORTED 或 BLOCKED，并记录 SHA-256、来源、大小、只读/可写、slot、filesystem、AVB 状态和依赖。

## 10. Guest 虚拟机配置

配置不是单一 CPU/RAM 数字，而是机器契约：

- architecture/ABI；
- vCPU 数量、CPU features、执行后端；
- RAM size、GPA layout、memory balloon/pressure policy；
- interrupt controller、timer、RTC；
- Guest Kernel、DTB、ramdisk、cmdline、bootconfig；
- boot protocol；
- virtio transport（mmio/PCI）及设备 feature；
- block device 拓扑、logical partition 映射、CoW；
- console、network、display、input、audio、GPU；
- Binder driver；
- SELinux/AVB/verity/security policy；
- userdata/metadata/OTA snapshot；
- Host capability/permission requirements。

建议首个 ARM64 profile 使用最小化虚拟板：2 vCPU、2 GiB RAM、UART/virtio-console、virtio-blk、RTC、基本中断/定时器。该配置只用于先启动最小 Linux Guest 的研发基线，不代表完整 Android GUI/GMS 的资源要求。

Android Guest 的资源预设可以从 2–4 vCPU、4 GiB RAM、8–16 GiB 数据盘开始做实验；复杂图形/GMS/多任务可增加到 4–8 vCPU、6–8 GiB RAM 和更大数据盘。必须通过目标设备可用内存、后台限制、热管理、实际启动峰值和长稳测试确定，不要硬编码成所有设备都支持的承诺。

## 11. Android 版本与 ROM 类型差异

| 版本/类型 | 主要差异 | 对 ZeroDroid 的影响 |
|---|---|---|
| Android 8 及以前 | Treble 尚未成为统一的现代分层基础；boot header v0；设备专属耦合高 | 旧式 boot/ramdisk、板级 Kernel/Vendor 强耦合；需要单独 legacy adapter |
| Android 9 | Treble/GSI、boot header v1 | 可开始使用 GSI/VINTF 作为通用系统路线；仍需匹配 vendor 和 Kernel |
| Android 10 | boot header v2；动态分区逐步进入设备布局 | 需要 liblp/super 支持，区分 physical/logical partitions |
| Android 11 | GKI、boot header v3、vendor_boot、Virtual A/B 体系 | Kernel/vendor ramdisk 拆分，必须解析 vendor_boot |
| Android 12 | boot header v4、多个 vendor ramdisk fragment、Virtual A/B compression | fragment table、ramdisk 类型和顺序成为启动输入 |
| Android 13 | 新设备常见 init_boot，generic ramdisk 从 boot 分离 | 组合 boot + init_boot + vendor_boot；升级设备仍可能旧布局 |
| Android 14/15 及更新版本 | 持续演进的 AIDL HAL、GKI、分区/OTA/安全组件；设备启动时采用的布局仍有差异 | 按真实镜像 header、fstab、LP metadata、VINTF 和 Kernel feature 检测，不用版本号猜测布局 |

ROM 类型差异：
- **AOSP GSI**：通用 system，通常更适合先做 Framework 启动基线；不含完整 OEM Vendor/Kernel/启动固件。
- **原厂 Stock ROM**：硬件适配完整但高度绑定真实 SoC/TEE/驱动，适配成本最高。
- **LineageOS**：通常仍依赖设备树、设备专属 Kernel、Vendor firmware/blobs；不能认为 ZIP 本身就是通用虚拟机。
- **Cuttlefish 虚拟设备镜像**：已经面向虚拟设备设计，适合作为虚拟硬件协议和 Guest boot 基线，但要确认其镜像、Kernel 和设备配置成套。
- **Microdroid**：轻量 pVM OS，用于 AVF payload；不是完整 Android Framework/Launcher/GMS ROM。
- **Linux Guest**：可先用于验证 CPU、内存、IRQ、timer、VirtIO、块设备、console 和网络，再进入 Android Framework 启动。

升级设备的 Android 版本不一定改变其最初采用的分区/boot 布局。所有版本差异都必须以实际镜像元数据为准。

## 12. Backend 与 AVF 边界

AVF 的官方参考实现目前以 ARM64 为主；x86_64 是非 protected VM 测试用途。AVF 组件包含 VirtualizationService、crosvm、pKVM、pvmfw、Guest Kernel/payload 和虚拟设备。crosvm 负责 VM 内存、vCPU 线程和虚拟设备后端。普通第三方 APK 不能假定具有 AVF System API 或 VM 管理权限。

Capability Probe 必须分开检测：
1. Host ABI/CPU virtualization feature；
2. Host Kernel KVM/pKVM/EL2 support；
3. VirtualizationService/AVF availability；
4. App permission/API access；
5. backend-supported guest architecture/device model；
6. actual VM create/boot smoke test；
7. nested virtualization capability（只有确有需要时单独测试）。

ROM 内含 AVF APEX、pvmfw 文件或 virtualization binaries，不等于 Host 有 AVF/pKVM，也不等于可创建 nested L2 Guest。

## 13. 上游源码与模块映射

以下映射优先复用 ZeroDroid 已登记的源码；目录存在不等于已完成集成。

| 功能 | 主要上游源码/工具 | ZeroDroid 模块 |
|---|---|---|
| ZIP/archive | libziparchive、libarchive、zlib、zstd、lz4、xz | native/image/archive |
| Sparse | AOSP system/core/libsparse、simg2img | native/image/sparse |
| Dynamic partitions | AOSP system/core/fs_mgr/liblp、lpdump、lpunpack、lpmake | native/image/super |
| OTA payload | AOSP system/update_engine、payload-dumper-go、protobuf | native/image/payload |
| Boot image | AOSP system/tools/mkbootimg、unpack_bootimg.py | native/boot |
| AVB | AOSP external/avb、avbtool、libavb | native/avb |
| DTB/DTBO | dtc、libufdt | native/boot/dtb |
| EXT4 | e2fsprogs/libext2fs | native/image/filesystem/ext4 |
| EROFS | erofs-utils | native/image/filesystem/erofs |
| F2FS | f2fs-tools | native/image/filesystem/f2fs |
| VINTF | libvintf、AOSP framework/native/platform source | native/vintf |
| SELinux | AOSP sepolicy、libselinux（需补充/核验上游） | native/compat/selinux |
| Kernel/GKI | android-common-kernel、kernel-superproject、kernel-configs | guest/kernel |
| Binder | kernel-binder、frameworks/native/libs/binder | guest/ipc |
| Virtualization | AVF、crosvm（研究/后端适配边界） | native/backend/avf、native/backend/native-vmm |
| VirtIO | virtio-spec、kernel-virtual-device、kernel-virtio-msg | native/virtio、guest/kernel |
| GPU | gfxstream、Mesa、ANGLE、SwiftShader、Vulkan headers/loader | native/display/gpu |
| Hash/provenance | OpenSSL/SHA-256、xxHash（仅非安全缓存用途） | core/provenance |

需要登记/核验的补充上游：
- F2FS userspace tools：`https://git.kernel.org/pub/scm/linux/kernel/git/jaegeuk/f2fs-tools.git`
- Brotli decoder（用于某些 OTA payload operation）：`https://github.com/google/brotli.git`
- liblp 和 libsparse 已在 AOSP system/core 范围内，不应重复创建虚假独立仓库条目。
- 对每个依赖记录 commit、submodule commit、license、LFS 状态、build target、ABI、patch 和实际调用点。

## 14. 实施阶段与验收

### R0 — Source/Format Inventory
- 导入样本：GSI、factory ZIP、full OTA、incremental OTA、super、boot、vendor_boot、init_boot、vbmeta、ext4、EROFS、F2FS。
- 建立格式探测、hash、provenance、空间预估和安全解包。
- 验收：所有输入都有结构化格式报告，损坏/恶意输入安全失败。

### R1 — Partition Parser
- GPT、sparse、payload、LP metadata、filesystem metadata。
- 验收：与 AOSP 官方工具差分一致；分区大小/offset/extent/slot 准确。

### R2 — Boot Artifact Parser
- boot header v0-v4、vendor_boot、ramdisk fragments、init_boot、DTB/DTBO、bootconfig。
- 验收：提取内容与官方 unpack_bootimg 输出一致；解析结果保留 provenance。

### R3 — Android Compatibility Analyzer
- SDK/ABI、Kernel、fstab、init、SELinux、VINTF、HAL、ELF、AVB、dm-verity、加密依赖。
- 验收：输出 BLOCKED/EXPERIMENTAL/SUPPORTED 的逐项原因，不把未知当兼容。

### R4 — Virtual Board + Guest Kernel
- 建立 ZeroDroid ARM64 virtual-board DTB/Kernel config。
- 首先实现 console、timer、interrupt、virtio-blk。
- 验收：最小 Linux Guest 从虚拟块设备读取 rootfs，正常关机。

### R5 — Android Guest First-stage
- Guest boot bundle、fstab、super/dm-linear、filesystem、SELinux、Binder。
- 验收：Kernel early boot、first-stage init、second-stage init、mount、SELinux、servicemanager 均有真实日志证据。

### R6 — Framework / GUI
- zygote、system_server、SurfaceFlinger、必要 HAL、display/input/network。
- 验收：Guest Launcher 可交互，重启和持久化正常。

### R7 — Advanced devices / OTA
- GPU、audio、camera、USB、Bluetooth、snapshot/COW、Guest OTA。
- 验收：每项能力单独有协议、驱动、性能、稳定性测试；不支持项明确展示。

## 15. 关键测试

- Parser fuzz：ZIP path traversal、symlink、整数溢出、truncated payload、sparse chunk 越界、LP extent 越界、boot header 错误、DTB overlay 异常。
- Filesystem：ext4/EROFS/F2FS 特性组合、压缩、xattr、SELinux label、超大 inode/目录。
- AVB：hash descriptor、hashtree、chain、rollback metadata、签名错误、损坏镜像。
- Kernel：CPU features、GIC、timer、MMU、VirtIO feature negotiation、queue reset、DMA/IOMMU 边界。
- Android：first-stage mount、dm-linear、dm-verity、SELinux denial、Binder transaction、VINTF service registration、zygote、system_server。
- Storage：CoW isolation、crash consistency、quota、snapshot merge、userdata persistence。
- Graphics：mapper ABI、format/modifier、stride、fence、buffer import/export、SurfaceFlinger。
- 每个测试记录 Host model/OS/kernel、Guest build/fingerprint、backend、Kernel revision、device profile、镜像 hash 和资源配置。

## 16. Guest 启动阶段状态

- G0：Kernel entry / early console。
- G1：Kernel drivers、IRQ/timer、块设备完成初始化。
- G2：first-stage init、fstab、logical partitions、mount。
- G3：second-stage init、SELinux、property service。
- G4：Guest Binder、servicemanager。
- G5：zygote、system_server。
- G6：SurfaceFlinger、必要 HAL。
- G7：Launcher 可交互、网络/输入/存储 smoke test。

UI 状态只能由真实 Kernel console、init log、service state 和 backend event 推进，不允许用计时器模拟启动进度。

## 17. 兼容性等级

- `PARSED`：容器和分区结构解析完成。
- `ANALYZED`：SDK/ABI/AVB/VINTF/Kernel/文件系统等分析完成。
- `BUNDLE_READY`：Boot Bundle 完整，所有硬依赖有来源或生成记录。
- `KERNEL_BOOTED`：Guest Kernel 实际运行并通过 G1。
- `ANDROID_INIT_READY`：达到 G3/G4。
- `FRAMEWORK_READY`：达到 G5。
- `INTERACTIVE`：达到 G7。
- `SUPPORTED`：在声明的 Host/Backend/Guest 组合上通过完整回归、稳定性和隔离测试。

只有解析成功不能显示“可启动”；只有 Kernel 启动不能显示“Android 已运行”。

## 18. 参考资料

- Android Partitions: https://source.android.com/docs/core/architecture/partitions
- Boot Image Header: https://source.android.com/docs/core/architecture/bootloader/boot-image-header
- Generic Boot: https://source.android.com/docs/core/architecture/partitions/generic-boot
- Vendor Boot: https://source.android.com/docs/core/architecture/partitions/vendor-boot-partitions
- Dynamic Partitions: https://source.android.com/docs/core/ota/dynamic_partitions
- Virtual A/B: https://source.android.com/docs/core/ota/virtual_ab
- GSI: https://source.android.com/docs/core/tests/vts/gsi
- VINTF compatibility matrices: https://source.android.com/docs/core/architecture/vintf/comp-matrices
- Device Tree / DTBO: https://source.android.com/docs/core/architecture/dto
- AVB: https://android.googlesource.com/platform/external/avb/
- AVF: https://source.android.com/docs/core/virtualization
- EROFS tools: https://android.googlesource.com/platform/external/erofs-utils/
- Boot image tools: https://android.googlesource.com/platform/system/tools/mkbootimg/

