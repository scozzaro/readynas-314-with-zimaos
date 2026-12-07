# NETGEAR ReadyNAS 314 with ZimaOS

**Giving a second life to the ReadyNAS RN314 — Legacy BIOS boot, existing RAID1 data preservation and original LCD support.**

![ZimaOS](https://img.shields.io/badge/ZimaOS-1.8.1-blue)
![Linux kernel](https://img.shields.io/badge/Linux-6.18.9-orange)
![Hardware](https://img.shields.io/badge/Hardware-ReadyNAS%20314-green)
![Boot Kit](https://img.shields.io/badge/Boot%20Kit-v0.1.0%20Preview-yellow)
![RAID](https://img.shields.io/badge/Storage-RAID1%20%2B%20Btrfs-blueviolet)

**Author:** Vincenzo Scozzaro — Italy 🇮🇹  
**Last documentation update:** 6 December 2026  
**Tested configuration:** ZimaOS 1.8.1, Linux kernel 6.18.9.

This independent community project documents a successful migration of a NETGEAR ReadyNAS 314 from ReadyNAS OS 6.10.10 to ZimaOS. The original NAS hardware has been reused, including the internal boot USB, original LCD panel and two 6 TB hard disks configured in RAID1, **without formatting the existing data volume**.

The project includes a reproducible boot configuration toolkit, technical documentation for preserving and registering the existing RAID1/Btrfs storage, and Linux LCD driver resources. It is not an official NETGEAR or IceWhale product or an officially supported installation procedure.

> [!WARNING]
> This repository documents a migration tested on one specific physical RN314. Before attempting any installation, make verified independent backups of both boot devices and all important data. Disconnect production data disks when installing or testing a new operating system or boot configuration. Never initialize or format an existing RAID in the ZimaOS interface. The automatic Boot Kit installation and restoration procedures are still a preview.

## Start here

| Objective | Resources |
|---|---|
| Understand the migration and prepare the system | [Complete migration manual — v3 (Italian)](Manuale_ReadyNAS_314_DebianJessie_a_ZimaOS-v3.docx) |
| Configure the RN314 with ZimaOS | [ZimaOS ReadyNAS 314 guide — v3 (Italian)](Guida_ZimaOS_ReadyNAS_314-v3.docx) |
| Prepare the Legacy BIOS boot bridge | [Boot Kit English guide](ReadyNAS-314-ZimaOS-Legacy-Boot-Kit/README.md) · [Italian guide](ReadyNAS-314-ZimaOS-Legacy-Boot-Kit/README-IT.md) |
| Preserve and register the original storage | [RAID1 and Btrfs guide — v3 (Italian)](Guida_ReadyNAS_314_ZimaOS_RAID1-v3.docx) |
| Recover the original LCD display | [LCD resources](zimaos-lcd/) · [Source files](src/) |
| Review the project documentation | [Documentation directory](doc/) |

Prefer the latest documented revision. Earlier versions are retained for reference and may describe superseded procedures.

## 1. Project objectives and achievements

The purpose of this project is to extend the useful life of the ReadyNAS 314 while retaining its hardware and the data already stored on it.

The following results have been achieved on the reference NAS:

- Installation of ZimaOS 1.8.1 on an independently installed external USB flash drive.
- Automatic boot through the original NETGEAR internal USB and its Syslinux bootloader.
- Preservation of the original two 6 TB drives and their Linux software RAID1 array without reformatting the existing Btrfs data volume.
- Recognition of the existing storage volume in the ZimaOS web dashboard through controlled, version-specific storage registration.
- Automatic RAID assembly and mounting after startup, with checks before applications are allowed to start.
- Recovery of the original 16×2 LCD display using a Linux kernel module adapted to the RN314 and kernel 6.18.9.
- Successful operation of Docker applications, including a Firebird 5 database and a PHP/Apache ERP application.

The result is a working modern NAS on legacy hardware. The approach is intended to preserve functioning equipment, reduce electronic waste and share reproducible technical information with the community.

## 2. Tested hardware and software

| Component | Reference configuration |
|---|---|
| NAS | NETGEAR ReadyNAS 314 (RN314) |
| Original operating system | ReadyNAS OS 6.10.10 |
| Processor | Intel Atom D2701, 2.13 GHz, x86-64, 2 cores / 4 threads |
| RAM | 4 GB installed; approximately 3.8 GiB reported by Linux |
| Original internal USB | 250,609,664 bytes (approximately 239 MiB), with FAT boot partition |
| External system device | Samsung USB flash drive, 32 GB in the original tested installation |
| Data drives | Two Western Digital WD Red Plus 6 TB drives |
| Data array | Linux software RAID1 (`mdadm`) |
| Data filesystem | Btrfs |
| Usable RAID capacity | Approximately 6 TB decimal / 5.45 TiB |
| Operating system | ZimaOS 1.8.1 |
| Kernel | Linux 6.18.9 |
| LCD | Original RN314 16×2 panel, working with adapted `rn314` kernel module |
| Hardware virtualization | Not available in the tested CPU configuration; Docker applications do not require VT-x |

The reference installation uses Legacy BIOS boot via the original internal USB. It is not the standard UEFI installation method described in the official ZimaOS instructions.

## 3. System architecture

```text
NETGEAR ReadyNAS 314
│
├── Original internal USB (FAT / Syslinux)
│   ├── Original NETGEAR boot files retained
│   ├── ZimaOS bzImage — Linux 6.18.9
│   └── Modified SYSLINUX.CFG — default: ZimaOS
│
├── External USB — installed ZimaOS 1.8.1
│   ├── Kernel A / System A
│   ├── Kernel B / System B
│   ├── Persistent system and application configuration
│   └── Docker engine and container images
│
├── SATA drives: two 6 TB HDDs
│   └── Linux software RAID1
│       └── Original Btrfs filesystem
│           └── /media/readynas
│               ├── Existing NAS data
│               ├── Firebird database data
│               └── ERP application files
│
└── Original LCD panel
    └── RN314 kernel module and LCD service
```

The system USB and the data RAID remain distinct. The reference array retains its original Linux RAID metadata and Btrfs filesystem. The original disk paths, array numbers and UUIDs are not universal and must be identified on each individual NAS.

## 4. Legacy BIOS Boot Kit — v0.1.0 Preview

The [ReadyNAS 314 – ZimaOS Legacy BIOS Boot Kit](ReadyNAS-314-ZimaOS-Legacy-Boot-Kit/) is a dedicated source-only toolkit for preparing the two files required by the custom internal-USB boot bridge.

The original working arrangement is:

```text
Legacy BIOS → Internal USB / Syslinux
            → bzImage from external ZimaOS kernel slot A
            → root=PARTUUID=<actual system A GPT PARTUUID>
            → ZimaOS installed on external USB (rauc.slot=A)
```

The Syslinux configuration switches the default boot entry to ZimaOS, enables the prompt, and sets a 10-second timeout. The original NETGEAR kernel, initramfs, root archive, Syslinux bootloader and existing menu entries are retained. The original recovery entries are not a guarantee of safe operation with production disks connected.

### What the kit provides

| Component | Purpose |
|---|---|
| `prepare` | Extracts the Linux kernel from a local SquashFS kernel partition image and generates the boot configuration on macOS or Linux |
| `prepare-linux` | Identifies the slot A kernel and system partitions on an explicitly selected external USB under Linux |
| `verify` | Checks bundle integrity, the kernel and configuration; optionally compares the installed boot files |
| `backup` | Creates a verified file-level backup and records the internal USB identity |
| `install` | Checks the target and proposed files; performs writes only with explicit `--apply` and confirmation |
| `restore` | Checks and restores the verified original configuration; performs writes only with explicit `--apply` and confirmation |

The automated installation and restoration require a separate Linux maintenance environment. Do not execute them on the production ZimaOS NAS. A complete independently verified cold image backup is required in addition to the file-level backup.

**No full internal USB image, proprietary NETGEAR firmware or ZimaOS kernel binary is distributed as part of the Boot Kit.** Users supply their own official ZimaOS distribution and original Syslinux configuration. Do not publish generated bundles, original backups, device IDs or private system images.

### Validation — 6 December 2026

The original boot bridge has successfully booted the physical RN314. Both external kernel partition images were then copied read-only and analyzed on an Intel Mac running macOS 26 with Python 3.12 and LZO-capable `unsquashfs`. The Boot Kit generated the same boot files as the working NAS.

| Test | Result |
|---|---|
| Physical RN314 boot using manually prepared bridge | ✅ Passed |
| Both kernel partitions (SquashFS 4.0 / LZO) extracted | ✅ Passed |
| Size of each kernel partition image | 25,165,824 bytes |
| Internal kernel, extracted kernel A and extracted kernel B | ✅ Identical SHA-256; each 15,159,488 bytes |
| Original Syslinux configuration | 522 bytes |
| Generated Syslinux configuration | 670 bytes; identical SHA-256 to the running NAS |
| `bootkit.py prepare` with actual input files on macOS | ✅ Passed |
| `bootkit.py verify` on macOS | ✅ Passed |
| Offline synthetic unit tests, including simulated install/restore | ✅ 8/8 passed |
| Automated physical installation and restoration | ⚠️ Not yet tested |
| Changes to the production NAS during macOS validation | None |

Reference kernel SHA-256:

```text
ec254c28067d829da827ac54be223b47534d6b2ac72ad1dea397706830e8eb90
```

The tested ZimaOS build's `unsquashfs` does not support LZO; the Homebrew version on the Mac successfully extracted both kernel images. The full report includes the original and generated configuration checksums in the Boot Kit documentation. Those configuration checksums are reference values only: every user must select the actual PARTUUID of their own installed ZimaOS system partition.

### Boot Kit documentation

- [English documentation](ReadyNAS-314-ZimaOS-Legacy-Boot-Kit/README.md)
- [Italian documentation](ReadyNAS-314-ZimaOS-Legacy-Boot-Kit/README-IT.md)
- [Python source](ReadyNAS-314-ZimaOS-Legacy-Boot-Kit/bootkit.py)
- [Unit tests](ReadyNAS-314-ZimaOS-Legacy-Boot-Kit/tests/test_bootkit.py)
- [Test record](ReadyNAS-314-ZimaOS-Legacy-Boot-Kit/TESTS.txt)
- [Publication checklist](ReadyNAS-314-ZimaOS-Legacy-Boot-Kit/PUBLICATION.md)

To run the offline tests from a checked-out copy:

```bash
cd ReadyNAS-314-ZimaOS-Legacy-Boot-Kit
python3 -m unittest discover -s tests -v
```

The Boot Kit is deliberately marked as a **Preview**. The kernel extraction and configuration generation are validated, but the new automated USB write procedures still require physical validation using spare media and an independent recovery environment.

## 5. Preserving the original RAID1 and Btrfs data

One of the main goals of the migration was to keep the existing ReadyNAS storage without reformatting either data disk.

On the reference NAS, the two 6 TB drives already contained a Linux software RAID1 array and a Btrfs filesystem. ZimaOS was able to access the existing data after assembly and mounting, but the storage was not initially integrated into the ZimaOS dashboard.

A controlled startup sequence was developed to address the interaction between the legacy RAID and the ZimaOS local-storage service:

1. Remove only the stale experimental registration, where applicable, before the ZimaOS initialization stage.
2. Allow the initial local-storage service to complete.
3. Identify the correct existing RAID by verified member identities and array/filesystem UUIDs, then assemble and mount it at the intended path.
4. Start the regular local-storage service and allow it to stabilize.
5. Register the verified RAID with the ZimaOS local-storage database.
6. Verify the mount, RAID health, capacity and storage API response repeatedly.
7. Permit Docker and Samba to start only after the mount is confirmed.

This sequence was validated on the reference ZimaOS 1.8.1 installation. It is not a native universal RAID import function. The local-storage database schema and boot service behavior may change in future versions. Use the documented scripts and safeguards for the specific version, not a copied database from another device.

The reference RAID was reported as active with both members present (`[UU]`), and the dashboard showed a healthy RAID1 storage volume of approximately 6 TB. The filesystem remained Btrfs.

Read-only diagnostic examples:

```bash
cat /proc/mdstat
lsblk -o NAME,SIZE,TYPE,FSTYPE,MOUNTPOINTS
findmnt /media/readynas
curl -s http://127.0.0.1/v2/local_storage/storages
```

> [!IMPORTANT]
> Never click format, initialize or create a new RAID on disks containing data to be preserved. RAID1 is redundancy, not a backup. A mount directory can exist even when the real array is not mounted: database and web applications must not be allowed to write into that empty directory on the system USB.

**Detailed procedure:** [RAID1 migration and ZimaOS registration guide — v3](Guida_ReadyNAS_314_ZimaOS_RAID1-v3.docx).

## 6. Original LCD display support

The RN314 includes a 16×2 LCD display. The project restores this functionality under ZimaOS through an adapted Linux kernel module and associated service resources.

Reference module:

- Module: `rn314`
- Driver version: 1.1.0
- Tested kernel: Linux 6.18.9
- Kernel module license reported by `modinfo`: GPL

The LCD driver is kernel-version dependent. A future ZimaOS kernel update may require rebuilding or adapting the module. Use source code and build resources matching the installed kernel; preserve upstream authorship and applicable license notices.

Resources:

- [LCD directory](zimaos-lcd/)
- [Source directory](src/)
- [Additional documentation](doc/)
- [RN314 archive](_rn314_zimaos.zip)

Check the archive contents, compatibility and license before using or redistributing it. The Boot Kit itself does not install or modify the LCD driver.

## 7. Docker applications and data separation

The reference NAS also runs Docker workloads. Separating the system device from application data is important for reliability and recovery.

| Reference application | Persistent data or application-file location |
|---|---|
| Firebird 5 | `/media/readynas/firebird/data` |
| PHP/Apache ERP application | `/media/readynas/www/scozzaro` |
| Docker engine, images and other configuration | ZimaOS persistent system storage in the reference setup |

These are reference bind-mount paths, not mandatory directory names. A working mount guard must confirm the real expected Btrfs filesystem is mounted before starting dependent services. Retain independent application-consistent backups of database files and configuration.

The ERP application and production database are not required to reproduce the NAS migration. Keep proprietary applications and databases private; do not include them in public releases.

## 8. Suggested migration workflow

Follow the detailed manuals; this is a high-level overview, not a substitute for the safety and recovery steps.

1. **Inventory and backups.** Identify the RN314 hardware, both USB devices and RAID members. Verify independent backups of the original internal USB, the existing data and any application/database configuration.
2. **Prepare the external system device.** Install ZimaOS 1.8.1 on a separate USB using a compatible UEFI environment. Do not confuse an installer USB with the installed system device.
3. **Prepare the Legacy BIOS bridge.** Read the verified original Syslinux configuration and the external slot A kernel partition. Generate and verify the proposed files with the Boot Kit or follow the documented manual method.
4. **Test safely.** Use an offline maintenance environment and spare media first; disconnect production RAID disks during initial boot tests. Confirm the kernel version, root PARTUUID and RAUC slot.
5. **Recover existing storage.** Follow the RAID1 guide to identify, assemble and mount the existing array without formatting it. Verify the storage database and API before enabling dependent services.
6. **Enable hardware and applications.** Configure the compatible LCD module and startup services. Check Docker and Samba paths, database health and data access.
7. **Create recovery backups.** Keep verified images of both USB devices, system settings, the driver and independent copies of important data. Test recovery on separate media where possible.

## 9. Updates and known limitations

- The custom Syslinux entry boots a fixed copy of the slot A kernel from the internal USB and explicitly selects `rauc.slot=A` on the external USB.
- Standard GRUB/RAUC A/B boot selection and automatic rollback are bypassed by this arrangement. Updating ZimaOS without maintaining a compatible internal kernel and external root filesystem may prevent boot.
- Before any update, verify cold system backups and test the new kernel/rootfs pairing, LCD module and RAID/app startup safeguards in an isolated environment. Do not assume the documented kernel or database procedures remain valid after an update.
- The Boot Kit preview supports the tested kernel build and slot A only. It intentionally refuses to overwrite an existing patch or install an untested kernel.
- The legacy Intel Atom and 4 GB memory limit the workloads that are suitable for this NAS. The absence of hardware virtualization in the tested configuration makes conventional KVM virtual machines unsuitable; Docker is the practical application approach.
- This project has been validated on one RN314 configuration. Other ReadyNAS models, hardware revisions, USB layouts, firmware versions and ZimaOS releases may require additional investigation.

See the individual guides for details and the [Boot Kit limitations](ReadyNAS-314-ZimaOS-Legacy-Boot-Kit/README.md#5-updates-and-limitations).

## 10. Repository structure

```text
readynas-314-with-zimaos/
├── ReadyNAS-314-ZimaOS-Legacy-Boot-Kit/
│   ├── tests/
│   │   └── test_bootkit.py
│   ├── PUBLICATION.md
│   ├── README-IT.md
│   ├── README.md
│   ├── TESTS.txt
│   └── bootkit.py
├── doc/
├── src/
├── zimaos-lcd/
├── .gitignore
├── Guida_ReadyNAS_314_ZimaOS_RAID1-v3.docx
├── Guida_ReadyNAS_314_ZimaOS_RAID1.docx
├── Guida_ZimaOS_ReadyNAS_314-v3.docx
├── LICENSE
├── Manuale_ReadyNAS_314_DebianJessie_a_ZimaOS-v2.docx
├── Manuale_ReadyNAS_314_DebianJessie_a_ZimaOS-v3.docx
├── README.md
└── _rn314_zimaos.zip
```

### Documents in Italian

| Document | Revision |
|---|---|
| [Manuale ReadyNAS 314 — Debian Jessie a ZimaOS](Manuale_ReadyNAS_314_DebianJessie_a_ZimaOS-v3.docx) | v3 |
| [Guida ZimaOS ReadyNAS 314](Guida_ZimaOS_ReadyNAS_314-v3.docx) | v3 |
| [Guida ReadyNAS 314 — ZimaOS RAID1](Guida_ReadyNAS_314_ZimaOS_RAID1-v3.docx) | v3 |
| [Manuale ReadyNAS 314 — Debian Jessie a ZimaOS](Manuale_ReadyNAS_314_DebianJessie_a_ZimaOS-v2.docx) | v2, historical |
| [Guida ReadyNAS 314 — ZimaOS RAID1](Guida_ReadyNAS_314_ZimaOS_RAID1.docx) | Earlier version |
| [Boot Kit — Italian documentation](ReadyNAS-314-ZimaOS-Legacy-Boot-Kit/README-IT.md) | v0.1.0 Preview |

## 11. Project status

| Area | Status |
|---|---|
| Manual Legacy BIOS boot bridge on physical RN314 | Operational |
| ZimaOS 1.8.1 on external USB | Operational |
| Existing RAID1/Btrfs data volume | Preserved and accessible |
| Automatic RAID registration and mounting | Validated on reference installation |
| Original LCD | Operational on Linux 6.18.9 |
| Docker database and ERP services | Operational on reference installation |
| Boot Kit preparation and verification on macOS | Validated with actual input files |
| Boot Kit automated Linux write/install/restore | Preview — physical validation pending |
| New ZimaOS releases and automatic updates | Compatibility must be tested separately |

This is a technical status report, not a guarantee of availability or compatibility for every device.

## 12. License, contribution and acknowledgments

See the existing [LICENSE](LICENSE). Third-party software, modules and documentation retain their respective licenses and attribution. Do not assume the repository license grants rights to redistribute the entire NETGEAR firmware image or ZimaOS distribution. The Boot Kit is designed to work with the user's own legitimately obtained files without distributing third-party boot binaries.

Contributions and feedback are welcome. When reporting compatibility, include the NAS model, operating system/kernel versions, general device layout and relevant diagnostic output, but remove serial numbers, IP addresses, UUIDs, passwords, database contents, private keys and personal information. Clearly distinguish simulated tests from physical hardware tests and never attach raw USB backups.

Special thanks to the **ZimaOS and IceWhale Technology team**, the original RN314 driver authors and the wider Linux and open-source communities. Thanks to modern Linux software, the existing ReadyNAS hardware has been given a second life without discarding working equipment or formatting the original data volume.

**Vincenzo Scozzaro — Italy 🇮🇹**

### References

- [Official ZimaOS project and release images](https://github.com/IceWhaleTech/ZimaOS)
- [NETGEAR ReadyNAS RN314 support](https://www.netgear.com/support/product/rn314)
- [NETGEAR ReadyNAS downloads](https://kb.netgear.com/20684/ReadyNAS-Downloads)
- [NETGEAR open-source software information](https://www.downloads.netgear.com/files/GDC/2649_GPLv1.html)
- [SquashFS tools](https://github.com/plougher/squashfs-tools)
- [Homebrew SquashFS package](https://formulae.brew.sh/formula/squashfs)

*Independent community documentation. NETGEAR, ReadyNAS and ZimaOS are names of their respective owners.*



## Sensori termici (ReadyNAS 314 / ZimaOS)

Il kernel `6.18.9` espone `hwmon` per `coretemp` (Atom D2701) e `drivetemp` (dischi SATA). Non ci sono driver Super I/O (`it87`, `nct6775`, `f71882fg`), quindi gli RPM della ventola non sono leggibili e restano gestiti dal firmware.

### Modulo kernel

```bash
modprobe drivetemp
echo drivetemp > /etc/modules-load.d/drivetemp.conf

![ReadyNAS 314 - Hardware Sensors](images/sensori.png)
