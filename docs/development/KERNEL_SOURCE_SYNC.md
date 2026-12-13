# ACK / GKI / 双内核源码同步指南

## 1. 目标与目录布局

Host GKI 和 Guest Kernel 必须作为两个独立的完整源码工作树同步，分别保留 Repo 元数据、manifest 锁和各项目 commit SHA。两者当前默认使用同一 ACK manifest branch，但分别执行完整 repo init / repo sync，不共享工作树或构建输出。

默认源：
- Manifest：https://android.googlesource.com/kernel/manifest
- 默认分支：common-android16-6.12
- 下一代评估：common-android17-6.18（必须单独触发、单独锁定）
- 构建系统：Kleaf / Bazel

同步后 artifact 的根目录布局：

    ZeroVMDroid/
    ├── host-gki/                 # 完整 Host ACK/GKI Repo checkout
    │   ├── .repo/                # Repo metadata
    │   ├── common/
    │   ├── build/kernel/
    │   ├── .zerovmdroid-manifest.xml
    │   ├── .zerovmdroid-project-revisions.tsv
    │   └── .zerovmdroid-source-lock.env
    └── guest-kernel/             # 完整 Guest ACK/GKI Repo checkout
        ├── .repo/
        ├── common/
        ├── build/kernel/
        ├── .zerovmdroid-manifest.xml
        ├── .zerovmdroid-project-revisions.tsv
        └── .zerovmdroid-source-lock.env

## 2. 运行工作流

工作流文件：.github/workflows/sync-ack-gki-kernels.yml

1. 打开 GitHub Actions。
2. 选择 Sync Host GKI and Guest Kernel sources。
3. 点击 Run workflow。
4. 默认选择 common-android16-6.12；需要评估 Android 17 时另行选择 common-android17-6.18。
5. 工作流会启动两个独立 runner job：Host GKI 和 Guest Kernel。每个 job 都独立执行完整 Repo 同步，并上传自己的完整源码 artifact。
6. 两个 job 均成功后，分别下载两个 artifact，并解压到 ZeroVMDroid 仓库根目录的 host-gki/ 与 guest-kernel/。

每个 artifact 均包含隐藏的 .repo/ 元数据、完整 manifest checkout、固定 revision 清单和同步环境信息。保留这些文件，不要只复制 common/ 子目录。

## 3. 重要：Git 仓库与 Actions artifact 的区别

完整 ACK/GKI 工作树通常是数 GB、包含大量独立 Git project。GitHub 普通 Git 仓库不适合直接提交这类完整上游镜像：单文件超过 100 MiB 会被拒绝，仓库体积和历史也会快速膨胀。Git LFS 也有单文件、存储和带宽配额，不适合未经预算评估就将整个多仓库工作树逐文件转存。

因此本工作流将完整源码上传为与该仓库关联的 GitHub Actions artifacts，解压后目录就是仓库根目录布局；它不会自动把数 GB 源码 commit 到 main 或 PR 分支。Artifact 默认保留 30 天。若必须让源码长期可寻址，应采用独立源码镜像仓库/组织级存储或经过配额评估的 LFS，而不是把上游源码塞进应用主仓库 Git 历史。

## 4. Host 与 Guest 的工程边界

- Host GKI：物理 Android 设备内核。设备启动链、vendor modules、DTB/DTBO、firmware、AVB、KMI 必须按具体设备适配。
- Guest Kernel：VM 内运行的 ARM64 内核。独立配置 Guest Binder、VirtIO、虚拟 GIC/timer、Guest DTB、文件系统和 Android bootconfig。
- 两者可以使用相同 ACK manifest branch，但配置、patch、构建输出和验证必须分离。
- Guest 不得复用 Host vendor modules；Host Image 不能直接当作 Guest Image。
- 源码同步成功不等于内核编译成功，也不等于设备可启动或 GSI 已启动。

## 5. 同步后验证

每个源码目录均必须包含 .repo/、.zerovmdroid-manifest.xml、.zerovmdroid-project-revisions.tsv、.zerovmdroid-source-lock.env、manifest 所列的 common/、build/kernel/ 和其他 project。

可在下载解压后运行：

    cd host-gki && repo status
    cd ../guest-kernel && repo status

正式构建前还需要从锁定分支检查 Kleaf targets、配置和工具链版本，再建立独立的 out/host-gki/ 与 out/guest-kernel/。

## 6. 许可与分发

同步时保留上游每个 project 的 LICENSE、COPYING、NOTICE 和 Git 历史元数据。源码可下载不代表自动获得超出上游许可证的再分发权。不要在没有逐仓库许可审查前公开二次镜像。
