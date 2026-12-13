# ACK / GKI / 双内核源码同步指南

## 1. 同步目标

ZeroVMDroid 使用官方 Android kernel repo manifest 获取完整 ACK/GKI 源码和构建依赖。Host 与 Guest 是两个独立构建目标，但第一阶段共享同一份 ACK source checkout，使用独立配置、补丁、输出目录和测试记录，避免重复保存相同上游源码。

默认 manifest：
- 主线：`https://android.googlesource.com/kernel/manifest`
- 主线分支：`common-android16-6.12`
- 下一代参考：`common-android17-6.18`（通过 workflow 输入切换，不与 6.12 混合）
- 构建系统：Kleaf / Bazel；Android 14+ 不使用旧 `build.sh` 作为正式构建入口。

## 2. 工作流

文件：`.github/workflows/sync-ack-gki-kernels.yml`

触发：GitHub Actions → Sync ACK/GKI kernel source trees → Run workflow。

输入：
- `manifest_branch`：默认 `common-android16-6.12`。
- `sync_reference_sources`：是否额外同步 kernel/configs、Binder module 和 AVF 参考源码。

工作流在 runner 的项目根目录下生成：
- `kernel/ack/`：完整 repo manifest checkout，包含 common kernel、kernel/build(Kleaf)、manifest 管理数据、manifest 定义的 modules 和 toolchains。
- `kernel/host-gki/`：Host 专用配置/补丁/设备 profile（仓库维护）。
- `kernel/guest-kernel/`：Guest 专用配置/补丁/DTB 方案（仓库维护）。
- `kernel/source-lock/`：固定的 repo manifest、每个 project revision、工具链信息。

Host 和 Guest 从同一 ACK checkout 构建，但使用完全独立的配置和输出目录。不要把 Host Image 当成 Guest Image，也不要将 Host vendor modules 复制到 Guest。

## 3. 获取完整源码

官方方式是 Repo：
```bash
mkdir -p kernel/ack
cd kernel/ack
repo init -u https://android.googlesource.com/kernel/manifest \
  -b common-android16-6.12 --no-clone-bundle
repo sync -c --no-tags -j4
repo manifest -r -o ../source-lock/repo-manifest.xml
```

`repo sync` 会按 manifest 获取 common kernel、Kleaf/build system、manifest 中列出的 common modules、toolchain 和其他构建依赖。实际项目清单以锁定的 manifest 为准，不应在文档中静态假设某个模块一定存在。

可选参考源：
- `kernel/configs`：Android kernel config references。
- `kernel/common-modules/binder`：Binder module source（若该 branch 使用独立 module）。
- `platform/packages/modules/Virtualization`：AVF userspace/framework reference；它不是 Host GKI 或 Hypervisor 本身。

## 4. 独立构建原则

Host:
- config/patch/device profile：`kernel/host-gki/`
- 输出目录：`out/host-gki/`
- 目标：物理设备匹配的 Host GKI 与模块；必须匹配 KMI、vendor modules、DTB、boot chain。

Guest:
- config/patch/DTB profile：`kernel/guest-kernel/`
- 输出目录：`out/guest-kernel/`
- 目标：虚拟 ARM64 Guest Kernel、Guest DTB 和 Guest modules；需要 Binder、VirtIO、文件系统和 Android boot config。

正式构建入口必须从对应 ACK branch 的 Kleaf targets/configuration 获取。不能凭空假设一个统一 target 对所有 Android kernel branches 都存在。先列出/检查该 branch 的 Kleaf targets，再固定 ZeroVMDroid wrapper。

## 5. 同步后验证

```bash
repo status
repo manifest -r -o ../source-lock/repo-manifest.xml
repo forall -c 'printf "%s\t%s\n" "$REPO_PATH" "$(git rev-parse HEAD)"'
```

必须记录：
- manifest branch 和 manifest revision；
- 每个 repo path、remote、revision、commit SHA；
- Kleaf/Bazel 版本和预置 toolchain；
- Host/Guest config hash；
- 未同步/缺失的 manifest projects；
- 工作流 run ID 和 artifact digest。

## 6. 下载 workflow artifact

完整源码不会写入 Git 普通历史。workflow 将 `kernel/ack`、Host/Guest 配置目录和 source lock 打包成 artifact。下载 artifact 后，将其解压到本地 ZeroVMDroid 仓库根目录，保留 `kernel/ack/.repo` 以便后续 `repo sync`、分支切换和源码开发。

Artifact 的存在才表示该次源码同步完成；workflow 文件合并或创建成功不代表源码已下载。

## 7. 限制

- 完整 ACK/GKI 源码和预置工具链可能占用数 GB 存储和较长下载时间。
- GitHub-hosted runner 磁盘和 artifact 保留策略有上限；超限时应分拆为 source checkout 与 build artifact，不要退回 shallow clone 后宣称完整历史。
- 上游仓库各自保留 LICENSE/COPYING/NOTICE；同步不代表获得额外再分发权。
- 只下载源码不代表 Host GKI 能在任意设备启动，更不代表 Guest GSI 已可运行。
- Android 16/6.12 与 Android 17/6.18 的 KMI/ABI 必须分开处理。
