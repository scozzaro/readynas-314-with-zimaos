# ReadyNAS 314 – ZimaOS Legacy BIOS Boot Kit

**Preview 0.1.0 · English · Tested reference: ZimaOS 1.8.1 / Linux 6.18.9**

Community project for NETGEAR ReadyNAS RN314. This is an independent, unofficial boot bridge, not a NETGEAR or IceWhale product. The main project is [readynas-314-with-zimaos](https://github.com/scozzaro/readynas-314-with-zimaos).

**Status:** the original RN314 boot configuration has been tested on physical hardware. The matching kernel was independently extracted from both installed ZimaOS slots and matched the live internal-USB kernel byte for byte (SHA-256). The generator also reproduced the exact existing 670-byte Syslinux configuration from the owner’s original 522-byte configuration, matching both recorded checksums; private configuration files are not included. This new automation has passed offline unit tests, including a simulated install/restore, but has **not** been run against real USB devices or boot-tested. Review and test with spare media before use. Do not run installation or restoration on a production NAS.

[Italian documentation](README-IT.md)

## Architecture

    Legacy BIOS → original internal FAT USB / Syslinux
                  → added bzImage (kernel from external slot A)
                  → root=PARTUUID=<external casaos-system0> rauc.slot=A
                  → ZimaOS on independently installed external USB

The original NETGEAR kernel, initramfs, root archive, Syslinux bootloader, and existing menu entries remain untouched. Only a new kernel file and modified Syslinux configuration are needed. The kit does not include third-party binaries, firmware, the original Syslinux configuration, NAS IDs, private data, or images of either USB.

The official ZimaOS installation normally assumes UEFI: [official installation instructions](https://github.com/IceWhaleTech/ZimaOS). This bridge is not an official supported installation path.

## Requirements and safety

- An RN314 with an unmodified, working internal USB of approximately 250 MB (the reference disk is 250,609,664 bytes). Other layouts are not supported by this preview.
- A separately installed **ZimaOS 1.8.1** external USB. The installer medium alone is not the installed system. Use a separate UEFI computer or compatible virtual machine and follow the official installation instructions. The selected installation disk will be erased. Do not expose production RAID disks to an installer.
- A complete, independently verified **cold backup of the internal USB** before any changes, plus a verified backup of data and the external USB. Keep these private. A file backup is not a replacement for a complete image.
- A Linux maintenance environment with physical access to the devices, Python 3.8+, util-linux (`lsblk`, `blkid`, `findmnt`), and `unsquashfs` compiled with LZO support. On Debian, the package is `squashfs-tools`. For offline preparation on macOS, install Python 3 and `brew install squashfs` ([Homebrew formula](https://formulae.brew.sh/formula/squashfs)). Availability depends on your macOS version.
- Read-only preparation/extraction is supported on macOS or Linux. Automated USB writes are intentionally Linux-only and reject the running ZimaOS environment. No claim is made that every RN314 can boot a Linux rescue medium: establish an independent maintenance/recovery method first. If that is not possible, stop.
- Physically disconnect production data disks during installation and boot tests. The device under test must be independently identifiable. Never use `mkfs`, `mdadm --create`, `wipefs`, or select data disks in an installer. Do not boot factory/reinstall entries with production disks connected. The original boot menu is preserved, not certified safe for any particular disk state.
- The kit supports **slot A only**, not automatic A/B upgrades. It does not repair or import RAID1, change LCD drivers, or install Docker applications.

## 1. Offline backup and identification

Use the maintenance environment, not the live production ZimaOS. Identify the whole internal USB and its FAT partition by serial, size, transport and original NETGEAR file names. Identify the external installed USB separately:

    lsblk -o NAME,PATH,SIZE,TYPE,TRAN,MODEL,SERIAL,FSTYPE,PARTLABEL,PARTUUID,MOUNTPOINTS
    ls -l /dev/disk/by-id/

The paths below are **examples**, not device names to copy blindly. Assign the actual whole-device stable identifiers after inspecting the output. Do not use any HDD or disk containing live data.

With the original internal USB unmounted, save a full cold image using a trusted imaging tool to a different physical device, verify the byte length and SHA-256, and confirm the recovery procedure. Mount its FAT partition read-only for inspection, using its verified partition path. Example: `sudo mount -o ro /dev/disk/by-id/<confirmed-internal-partition> /mnt/rn314-internal`. Create the mount directory beforehand. Confirm the root contains `SYSLINUX.CFG`, `KERNEL`, `INITRD.GZ`, `ROOT.TLZ`, `ldlinux.sys`.

The following commands assume a working directory on a separate maintenance/backup disk and a confirmed FAT mountpoint:

    M=/mnt/rn314-internal
    EXT=/dev/disk/by-id/<confirmed-installed-ZimaOS-whole-disk>
    sudo python3 bootkit.py backup --mount "$M" --output "$PWD/original-backup"

This copies and verifies the original configuration (and any existing bzImage), saves checksums of the four original NETGEAR marker files, and records the target identity. It makes no writes to the internal USB. The backup directory must not already exist. Keep it private: it contains device identity and original configuration.

## 2. Prepare patch files (read only on source disks)

Linux (recommended — detects both slot A partitions on the explicitly selected external USB):

    sudo python3 bootkit.py prepare-linux \
      --external-disk "$EXT" \
      --original-config "$PWD/original-backup/SYSLINUX.CFG" \
      --output "$PWD/prepared"

Alternatively, acquire an image of the **installed** external USB's `casaos-kernel0` partition by a read-only imaging tool. Discover the GPT PARTUUID of `casaos-system0` on **that same disk** (not the filesystem UUID, not the kernel partition UUID). On Mac/Linux, prepare locally:

    python3 bootkit.py prepare \
      --kernel-image /path/to/kernel-A.img \
      --root-partuuid <actual-system0-GPT-PARTUUID> \
      --original-config /path/to/original/SYSLINUX.CFG \
      --output "$PWD/prepared"

Replace angle-bracketed placeholders before running. On Linux, prefer `prepare-linux` to avoid mistakes. The generator keeps the original file bit-for-bit, converts the generated config to LF line breaks, adds a new `ZimaOS` entry, switches the default from Normal, sets a 10-second timeout and enables the prompt. It preserves all existing boot entries. The kernel is extracted from the SquashFS file with LZO support, not copied from arbitrary offsets on the block device. The reference kernel SHA-256 is:

    ec254c28067d829da827ac54be223b47534d6b2ac72ad1dea397706830e8eb90

Reference size: 15,159,488 bytes. A different hash is not necessarily corruption, but **write operations in preview 0.1 are limited to that tested kernel**. The kernel checksum alone does not establish root filesystem compatibility; use the tested ZimaOS 1.8.1 installation and verify its paired system slot.

    python3 bootkit.py verify --bundle "$PWD/prepared"

The manifest and checksum list detect mismatches, not authenticity. Use official ZimaOS images and verified backups.

## 3. Install (do not use on an existing patched / production device)

In the same offline Linux maintenance environment:

    sudo python3 bootkit.py install --bundle "$PWD/prepared" \
      --mount "$M" --external-disk "$EXT" --backup "$PWD/original-backup"

This is **check only**. It confirms the internal FAT mount is exact, checks USB identity/size/transport and original marker file hashes, verifies the original config, requires absence of a pre-existing bzImage, checks capacity, verifies the external slot A PARTUUID and extracts its kernel again for an exact comparison.

Only after independent backups, offline testing, a successful check and explicit authorization to write the internal USB: mount the verified FAT partition read/write, rerun the same command with `--apply`, and type `INSTALL RN314 BOOT PATCH` if every displayed device is correct. The tool writes the new kernel first, flushes it, then replaces the config and verifies both. Never interrupt the writes; renaming on FAT is not a guarantee against power loss.

    sudo python3 bootkit.py verify --bundle "$PWD/prepared" --mount "$M"

Unmount both USB devices safely. Test first with production RAID disks disconnected. Booting ZimaOS from the external installed USB is a separate physical test:

    cat /proc/cmdline
    uname -r
    rauc status

Confirm the correct external system0 PARTUUID, `rauc.slot=A`, Linux 6.18.9 and booted slot A. Keep the original internal image available. A successful file comparison alone is **not** a successful hardware boot.

## 4. Restoration

Use the verified original backup from before this installation, with the original internal USB accessible in the Linux maintenance environment:

    sudo python3 bootkit.py restore --bundle "$PWD/prepared" \
      --mount "$M" --backup "$PWD/original-backup"

Check only. To restore, use `--apply` and type `RESTORE RN314 BOOT CONFIG`. It restores the original configuration first, then removes only the added kernel if its hash exactly matches the bundle. It refuses to delete different content or restore an unrelated backup. If unexpected modifications, a staging file (`.RN314-TEMP`), a damaged USB, or a failed boot prevents normal restoration, stop and use the previously tested full-image recovery procedure. Never restore an unrelated NAS image to your device.

## 5. Updates and limitations

The bridge boots a fixed kernel copied to the internal USB, with the **external slot A PARTUUID and rauc.slot=A**. Normal RAUC/GRUB A/B selection is bypassed. A ZimaOS update may install another kernel or rootfs into slot B, and later change slot A. Do **not** rely on automatic rollback or update the system blindly. Before updating, independently back up both USBs and test the new kernel/rootfs pairing, the LCD module and RAID/app safeguards in an isolated environment. This preview deliberately refuses to overwrite an existing patch or install an untested kernel; a separate tested upgrade process is required.

RAID mounting and storage registration are documented separately in the main project; the boot bridge alone does not import existing data. The original hardware-test result is not a promise of compatibility with any other hardware or configuration.

## 6. Repository contents

- `bootkit.py`: dependency-light CLI for preparation, verification, file backup, initial installation, and restoration.
- `tests/test_bootkit.py`: synthetic offline unit tests. Hardware discovery and production writes are mocked.
- `README-IT.md`: Italian guide.
- `PUBLICATION.md`: license and publication checklist.
- `TESTS.txt`: test record.

When the bundle was prepared using sudo on Linux, also use sudo for the verification command (the output directory is private).

Run the suite: `python3 -m unittest discover -s tests -v`. The scripts never contain the kernel or firmware. Do not commit any private backups, prepared bundle, real device manifest, SSH credentials, or raw image.

Credits: Vincenzo Scozzaro, Italy — original RN314 migration and physical validation. Thanks to the ZimaOS and IceWhale Technology team and to the authors of the original software.
