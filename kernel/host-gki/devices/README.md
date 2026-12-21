# Host GKI device profiles

Create one directory per exact device/board, not merely per SoC family.

Required profile files:

```text
<device-id>/
  device.yaml
  defconfig.fragment
  vendor-modules.txt
  boot-chain.md
  dtb-dtbo.md
  kmi/
    protected-exported-symbols.txt
```

`device.yaml` must identify manufacturer, product codename, SoC/board revision, Android release, exact ACK/GKI manifest branch and commit, kernel release, KMI generation, vendor image fingerprint, boot image format, page size, boot header version, AVB state, DTB/DTBO source and whether a supported Hypervisor backend is present.

Do not infer a compatible GKI branch from Android API level alone. Require exact vendor KMI and module compatibility evidence. The Host defconfig fragment must be generated from the selected device's upstream defconfig and verified through Kleaf's resolved .config. Do not add drivers based only on a device-node name.

A profile is not buildable until the user supplies a real device/SoC and a sourceable vendor kernel/module baseline. A generic ARM64 build remains a toolchain smoke test only.
