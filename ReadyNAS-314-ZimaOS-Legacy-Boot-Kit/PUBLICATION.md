# Publication checklist / Controlli prima della pubblicazione

This package is a source-only draft for the public RN314 repository. It is not a copy of NETGEAR firmware or a ZimaOS distribution.

- Confirm the original RN314 method by preparing a bundle from the user's saved source files and comparing its kernel/config with the running USB. This is a read-only comparison.
- Run the offline tests and review the code. Validate device detection and writes on spare media, then test physical boot without production disks.
- Decide the license for the newly authored scripts and documentation before publishing. No license selection is implied by this draft. Third-party software retains its own licenses.
- Do not upload NETGEAR `KERNEL`, `INITRD.GZ`, `ROOT.TLZ`, `ldlinux.sys`; do not upload ZimaOS `bzImage`, installed system images, original internal images, metadata or private backups. Users obtain their own official distributions and original configurations. No third-party binaries are embedded.
- Keep generated `prepared` bundles and backups private: they contain actual PARTUUIDs, device identities or original licensed content.
- Mark the release as a **preview**, not a fully validated automated installer. Explain that physical boot was validated only for the existing manually prepared setup, not for this new installer.
- No changes were made to the author's NETGEAR NAS or GitHub repository by generating this package.

References:
- https://github.com/IceWhaleTech/ZimaOS
- https://kb.netgear.com/20684/ReadyNAS-Downloads
- https://www.downloads.netgear.com/files/GDC/2649_GPLv1.html
- https://github.com/plougher/squashfs-tools
- https://formulae.brew.sh/formula/squashfs
