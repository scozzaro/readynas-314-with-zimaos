#!/usr/bin/env python3
"""RN314 legacy boot bridge. No raw device writes; slot A only."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import tempfile

VERSION = "0.1.0"
KNOWN_HASH = "ec254c28067d829da827ac54be223b47534d6b2ac72ad1dea397706830e8eb90"
UUID_RE = re.compile(r"[0-9a-f]{8}(?:-[0-9a-f]{4}){3}-[0-9a-f]{12}", re.I)
FILES = ("SYSLINUX.CFG.original", "SYSLINUX.CFG", "bzImage", "manifest.json")
MARKERS = ("KERNEL", "INITRD.GZ", "ROOT.TLZ", "ldlinux.sys")
MIN_FREE = 1024 * 1024

def require(condition, message):
    if not condition:
        raise ValueError(message)

def run(*args):
    return subprocess.check_output(args, text=True).strip()

def digest(path):
    h = hashlib.sha256()
    with Path(path).open("rb") as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()

def regular(path):
    p = Path(path)
    require(p.is_file() and not p.is_symlink(), f"Not a regular file: {p}")
    return p

def uuid_value(value):
    require(isinstance(value, str) and UUID_RE.fullmatch(value), "Invalid GPT PARTUUID")
    return value.lower()

def kernel_check(path):
    p = regular(path)
    with p.open("rb") as f:
        f.seek(510)
        require(f.read(2) == b"\x55\xaa", "Invalid x86 boot signature")
        f.seek(514)
        require(f.read(4) == b"HdrS", "Missing Linux x86 boot header (HdrS)")
    require(p.stat().st_size >= 1024 * 1024, "Kernel image too small")
    return digest(p)

def render_config(original, root_uuid):
    """Preserve every original boot entry; change only the global boot options."""
    root_uuid = uuid_value(root_uuid)
    require(len(original) <= 65536, "Unexpectedly large Syslinux configuration")
    txt = original.decode("ascii")
    require("\x00" not in txt, "Binary configuration")
    lines = txt.splitlines()
    labels = [x.group(1).lower() for line in lines
              if (x := re.fullmatch(r"\s*label\s+(\S+)\s*", line, re.I))]
    require("normal" in labels and "zimaos" not in labels, "Expected unmodified Netgear configuration")
    require(len(labels) == len(set(labels)), "Duplicate boot labels")
    first = next(i for i, line in enumerate(lines) if re.match(r"\s*label\s+", line, re.I))
    replacements = {"timeout": "timeout 100", "prompt": "prompt 1", "default": "default ZimaOS"}
    counts = dict.fromkeys(replacements, 0)
    out = []
    for i, line in enumerate(lines):
        match = re.fullmatch(r"\s*(timeout|prompt|default)\s+(\S+)\s*", line, re.I)
        if i < first and match:
            name, val = match.group(1).lower(), match.group(2)
            counts[name] += 1
            if name == "default":
                require(val.lower() == "normal", "Original default must be Normal")
            out.append(replacements[name])
            if name == "default":
                out.extend(["", "label ZimaOS", "kernel bzImage",
                            "append rootwait net.naming-scheme=v250 fsck.repair=yes "
                            f"root=PARTUUID={root_uuid} rauc.slot=A"])
        else:
            out.append(line)
    require(all(v == 1 for v in counts.values()), "Expected exactly one global timeout, prompt and default")
    require(not any(re.match(r"\s*(include|config)\s+", l, re.I) for l in lines),
            "Automatic patch does not support included configuration files")
    return ("\n".join(out) + "\n").encode("ascii")

def new_dir(path):
    p = Path(path).expanduser().resolve()
    p.mkdir(mode=0o700, parents=False, exist_ok=False)
    return p

def write_json(path, data):
    path.write_text(json.dumps(data, indent=2, sort_keys=True) + "\n", encoding="utf-8")

def read_json(path):
    return json.loads(regular(path).read_text(encoding="utf-8"))

def extract(image, out):
    image = Path(image)
    require(image.is_file() or image.is_block_device(), f"Missing kernel image: {image}")
    require(shutil.which("unsquashfs"), "Install LZO-capable unsquashfs first")
    with out.open("xb") as f:
        subprocess.run(["unsquashfs", "-cat", str(image), "bzImage"], stdout=f, check=True)
    return kernel_check(out)

def prepare(image, root_uuid, config, output):
    root_uuid = uuid_value(root_uuid)
    original = regular(config).read_bytes()
    proposed = render_config(original, root_uuid)
    output = Path(output).expanduser().resolve()
    require(not output.exists(), f"Output already exists: {output}")
    # Stage in a fresh directory, expose complete bundle only on success.
    with tempfile.TemporaryDirectory(prefix=".rn314-stage-", dir=output.parent) as tmp:
        stage = Path(tmp) / "bundle"
        stage.mkdir(mode=0o700)
        sha = extract(image, stage / "bzImage")
        (stage / "SYSLINUX.CFG.original").write_bytes(original)
        (stage / "SYSLINUX.CFG").write_bytes(proposed)
        write_json(stage / "manifest.json", {"format": 1, "slot": "A", "root_partuuid": root_uuid,
                                            "kernel_sha256": sha})
        (stage / "SHA256SUMS").write_text("".join(f"{digest(stage / n)}  {n}\n" for n in FILES))
        verify_bundle(stage)
        require(not output.exists(), "Output directory appeared during preparation")
        stage.rename(output)
    print(f"Prepared: {output}\nKernel SHA256: {sha}")
    print("Matches tested ZimaOS 1.8.1 kernel" if sha == KNOWN_HASH else
          "WARNING: kernel differs from tested build; hardware boot not validated for this build.")
    print("No USB files or block devices were written.")

def verify_bundle(bundle):
    p = Path(bundle).resolve()
    lines = regular(p / "SHA256SUMS").read_text().splitlines()
    expected = {}
    for line in lines:
        m = re.fullmatch(r"([0-9a-f]{64})  (\S+)", line)
        require(m and m[2] in FILES and m[2] not in expected, "Invalid bundle checksum list")
        expected[m[2]] = m[1]
    require(set(expected) == set(FILES), "Incomplete checksum list")
    for n, sha in expected.items():
        require(digest(regular(p / n)) == sha, f"Checksum mismatch: {n}")
    m = read_json(p / "manifest.json")
    require(m.get("format") == 1 and m.get("slot") == "A", "Unsupported bundle")
    require(kernel_check(p / "bzImage") == m.get("kernel_sha256"), "Kernel hash mismatch")
    require(render_config((p / "SYSLINUX.CFG.original").read_bytes(),
                          m["root_partuuid"]) == (p / "SYSLINUX.CFG").read_bytes(),
            "Config does not match patch and slot A")
    return p, m

def linux_only():
    require(sys.platform.startswith("linux"), "Device discovery / USB writes require Linux.")
    for tool in ("lsblk", "blkid", "findmnt"):
        require(shutil.which(tool), f"Missing dependency: {tool}")

def block(path):
    p = Path(path).resolve()
    require(p.is_block_device(), f"Not a block device: {p}")
    return str(p)

def lsblk(device, *fields, tree=False):
    args = ["lsblk", "-J", "-b", "-p", "-o", ",".join(fields)]
    if not tree:
        args.append("-d")
    data = json.loads(run(*args, device))["blockdevices"]
    require(len(data) == 1, "Ambiguous block device")
    return data[0]

def probe(path, key):
    return run("blkid", "-p", "-s", key, "-o", "value", path)

def discover_external(disk):
    linux_only()
    d = block(disk)
    row = lsblk(d, "NAME", "TYPE", "TRAN", "PARTLABEL", tree=True)
    require(row["type"] == "disk" and row.get("tran") == "usb", "Select an installed external USB disk")
    def select(label):
        matches = [c["name"] for c in row.get("children", []) if
                   c.get("partlabel") == label and c["type"] == "part"]
        require(len(matches) == 1, f"Expected exactly one {label} on selected USB")
        return block(matches[0])
    k = select("casaos-kernel0")
    s = select("casaos-system0")
    require(probe(k, "TYPE") == "squashfs" and probe(s, "TYPE") == "squashfs",
            "Unexpected kernel or system filesystem")
    return d, k, uuid_value(probe(s, "PART_ENTRY_UUID"))

def inspect_internal(mount):
    linux_only()
    p = Path(mount).resolve()
    require(p.is_dir(), "Internal USB mount directory missing")
    rows = json.loads(run("findmnt", "-J", "-M", str(p), "-o", "SOURCE,FSTYPE,OPTIONS,TARGET"))["filesystems"]
    require(len(rows) == 1 and Path(rows[0]["target"]).resolve() == p,
            "Target must be an exact mountpoint (not a directory on some other filesystem)")
    r = rows[0]
    require(r["fstype"] == "vfat", "Internal USB must be FAT")
    dev = block(r["source"])
    part = lsblk(dev, "NAME", "TYPE", "PKNAME", "SIZE")
    require(part["type"] == "part" and part.get("pkname"), "Expected a FAT partition on USB")
    parent = part["pkname"]
    parent = parent if parent.startswith("/dev/") else "/dev/" + parent
    parent = block(parent)
    disk = lsblk(parent, "NAME", "TYPE", "TRAN", "SIZE", "SERIAL")
    require(disk["type"] == "disk" and disk["tran"] == "usb" and
            200 * 1024**2 <= int(disk["size"]) <= 300 * 1024**2,
            "Not the expected ~250 MB ReadyNAS internal USB; stop and inspect")
    require(disk.get("serial"), "USB serial unavailable; cannot safely identify target")
    for n in ("SYSLINUX.CFG", *MARKERS):
        regular(p / n)
    identity = {"usb_serial": disk["serial"], "disk_bytes": int(disk["size"]),
                "partition_bytes": int(part["size"]), "fs_uuid": run("blkid", "-s", "UUID", "-o", "value", dev)}
    return p, parent, identity, "rw" in r["options"].split(",")

def ensure_separate(p, internal):
    require(Path(p).resolve().stat().st_dev != internal.stat().st_dev,
            "Backup and bundle must not be stored on internal USB")

def backup(mount, output):
    p, disk, identity, _ = inspect_internal(mount)
    out = Path(output).expanduser().resolve()
    require(out.parent.is_dir(), "Backup parent must already exist")
    ensure_separate(out.parent, p)
    out = new_dir(out)
    names = ["SYSLINUX.CFG"]
    if (p / "bzImage").exists() or (p / "bzImage").is_symlink():
        names.append("bzImage")
    checks = {}
    for n in names + list(MARKERS):
        src = regular(p / n)
        checks[n] = digest(src)
        if n in names:
            shutil.copyfile(src, out / n)
            require(digest(out / n) == checks[n], f"Backup copy failed: {n}")
    write_json(out / "backup.json", {"format": 1, "identity": identity, "files_saved": names,
                                     "checksums": checks})
    print(f"File backup verified: {out}\nInternal disk (read only): {disk}\n"
          "This is NOT a complete raw image. Keep a separate offline full-device backup.")

def check_backup(backup_path, identity, p):
    b = Path(backup_path).resolve()
    ensure_separate(b, p)
    info = read_json(b / "backup.json")
    require(info.get("format") == 1 and info.get("identity") == identity,
            "Backup is not for this exact internal USB")
    names = info.get("files_saved")
    require(names in (["SYSLINUX.CFG"], ["SYSLINUX.CFG", "bzImage"]), "Invalid backup manifest")
    checks = info["checksums"]
    for n in names:
        require(digest(regular(b / n)) == checks[n], f"Backup checksum mismatch: {n}")
    for n in MARKERS:
        require(digest(regular(p / n)) == checks[n], f"Original Netgear file changed: {n}")
    return b, info

def explicit_write(apply, rw, phrase):
    if not apply:
        print("CHECK ONLY: no changes made. Add --apply only after a full offline image backup.")
        return False
    require(os.geteuid() == 0, "Root privileges are required for writes")
    require(rw, "Target is mounted read-only; refusing writes")
    if Path("/etc/os-release").exists():
        require(not re.search(r'^ID=["\']?zimaos["\']?\s*$', Path("/etc/os-release").read_text(), re.I | re.M),
                "Do not modify the live ZimaOS boot USB; use a separate Linux maintenance environment")
    require(sys.stdin.isatty(), "Interactive terminal required")
    require(input(f"Type {phrase} to proceed: ") == phrase, "Cancelled")
    return True

def sync_dir(p):
    # sync flushes the removable FAT device; atomic rename is not a power-loss guarantee.
    os.sync()

def replace_file(source, destination, expected_sha):
    p = Path(destination)
    tmp = p.parent / (p.name + ".RN314-TEMP")
    require(not tmp.exists() and not tmp.is_symlink(), f"Staging file already exists: {tmp}")
    with tmp.open("xb") as f, regular(source).open("rb") as src:
        shutil.copyfileobj(src, f)
        f.flush()
        os.fsync(f.fileno())
    require(digest(tmp) == expected_sha, "Staging checksum mismatch")
    os.replace(tmp, p)
    sync_dir(p.parent)
    require(digest(p) == expected_sha, f"Written file checksum mismatch: {p}")

def install(bundle, mount, external_disk, backup_path, apply=False):
    bundle, m = verify_bundle(bundle)
    d, k, uid = discover_external(external_disk)
    p, internal_disk, identity, rw = inspect_internal(mount)
    require(d != internal_disk and uid == m["root_partuuid"], "External disk or slot A PARTUUID mismatch")
    ensure_separate(bundle, p)
    b, info = check_backup(backup_path, identity, p)
    require(info["files_saved"] == ["SYSLINUX.CFG"], "Only initial installation from unmodified USB is supported")
    require(digest(p / "SYSLINUX.CFG") == info["checksums"]["SYSLINUX.CFG"] ==
            digest(bundle / "SYSLINUX.CFG.original"), "Current config does not match original backup")
    require(not (p / "bzImage").exists() and not (p / "bzImage").is_symlink(),
            "bzImage already exists; refusing to overwrite an existing patch")
    require(shutil.disk_usage(p).free >= (bundle / "bzImage").stat().st_size + MIN_FREE,
            "Not enough free space on internal USB")
    with tempfile.TemporaryDirectory(prefix="rn314-verify-") as t:
        require(extract(k, Path(t) / "bzImage") == m["kernel_sha256"],
                "Bundle kernel differs from selected external slot A")
    require(m["kernel_sha256"] == KNOWN_HASH,
            "Unknown kernel build; version 0.1 allows writes only for the tested kernel SHA256")
    print(f"Internal: {internal_disk}  serial={identity['usb_serial']}\nExternal: {d}\nSlot A: {uid}")
    if not explicit_write(apply, rw, "INSTALL RN314 BOOT PATCH"):
        return
    require(inspect_internal(mount) == (p, internal_disk, identity, True), "Target changed during confirmation")
    check_backup(backup_path, identity, p)
    require(digest(p / "SYSLINUX.CFG") == info["checksums"]["SYSLINUX.CFG"] and
            not (p / "bzImage").exists() and not (p / "bzImage").is_symlink(),
            "Target files changed during confirmation")
    require(discover_external(external_disk) == (d, k, uid), "External USB changed during confirmation")
    replace_file(bundle / "bzImage", p / "bzImage", m["kernel_sha256"])
    replace_file(bundle / "SYSLINUX.CFG", p / "SYSLINUX.CFG", digest(bundle / "SYSLINUX.CFG"))
    verify_installed(bundle, p)
    print("Files installed and verified. Unmount safely before reboot; physical boot not tested by this script.")

def verify_installed(bundle, mount):
    bundle, m = verify_bundle(bundle)
    p = Path(mount).resolve()
    for n in ("SYSLINUX.CFG", "bzImage"):
        require(digest(regular(p / n)) == digest(bundle / n), f"Installed {n} differs")
    print("Installed files match verified bundle (not a hardware boot test).")

def restore(bundle, mount, backup_path, apply=False):
    bundle, m = verify_bundle(bundle)
    p, disk, identity, rw = inspect_internal(mount)
    ensure_separate(bundle, p)
    b, info = check_backup(backup_path, identity, p)
    require(info["files_saved"] == ["SYSLINUX.CFG"] and
            info["checksums"]["SYSLINUX.CFG"] == digest(bundle / "SYSLINUX.CFG.original"),
            "Backup is not the pre-install configuration for this bundle")
    current = digest(p / "SYSLINUX.CFG")
    orig = info["checksums"]["SYSLINUX.CFG"]
    patched = digest(bundle / "SYSLINUX.CFG")
    require(current in (orig, patched), "Current configuration has unexpected changes; manual review required")
    image = p / "bzImage"
    exists = image.exists() or image.is_symlink()
    if exists:
        require(kernel_check(image) == m["kernel_sha256"], "Unexpected bzImage; refusing deletion")
    print(f"Restore original configuration on {disk}; remove only the known added kernel if present.")
    if not explicit_write(apply, rw, "RESTORE RN314 BOOT CONFIG"):
        return
    require(inspect_internal(mount) == (p, disk, identity, True), "Target changed during confirmation")
    check_backup(backup_path, identity, p)
    require(digest(p / "SYSLINUX.CFG") == current, "Target config changed during confirmation")
    require((image.exists() or image.is_symlink()) == exists, "Target kernel changed during confirmation")
    if exists:
        require(kernel_check(image) == m["kernel_sha256"], "Unexpected bzImage")
    if current != orig:
        replace_file(b / "SYSLINUX.CFG", p / "SYSLINUX.CFG", orig)
    if exists:
        image.unlink()
        sync_dir(p)
    require(digest(p / "SYSLINUX.CFG") == orig and not image.exists(), "Restore verification failed")
    print("Original boot files restored. No firmware or RAID structures modified.")

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", action="version", version=VERSION)
    sub = parser.add_subparsers(dest="cmd", required=True)
    a = sub.add_parser("prepare", help="Extract kernel from local image; Mac/Linux")
    a.add_argument("--kernel-image", required=True)
    a.add_argument("--root-partuuid", required=True)
    a.add_argument("--original-config", required=True)
    a.add_argument("--output", required=True)
    a = sub.add_parser("prepare-linux", help="Read slot A from selected installed USB")
    a.add_argument("--external-disk", required=True)
    a.add_argument("--original-config", required=True)
    a.add_argument("--output", required=True)
    a = sub.add_parser("verify")
    a.add_argument("--bundle", required=True)
    a.add_argument("--mount", help="Compare installed files if specified")
    a = sub.add_parser("backup")
    a.add_argument("--mount", required=True)
    a.add_argument("--output", required=True)
    for name in ("install", "restore"):
        a = sub.add_parser(name, help="Check only unless --apply")
        a.add_argument("--bundle", required=True)
        a.add_argument("--mount", required=True)
        a.add_argument("--backup", required=True)
        if name == "install":
            a.add_argument("--external-disk", required=True)
        a.add_argument("--apply", action="store_true")
    args = parser.parse_args()
    if args.cmd == "prepare":
        prepare(args.kernel_image, args.root_partuuid, args.original_config, args.output)
    elif args.cmd == "prepare-linux":
        _, k, uid = discover_external(args.external_disk)
        prepare(k, uid, args.original_config, args.output)
    elif args.cmd == "verify":
        _, m = verify_bundle(args.bundle)
        print(f"Bundle OK; slot A PARTUUID={m['root_partuuid']} SHA256={m['kernel_sha256']}")
        if args.mount:
            verify_installed(args.bundle, args.mount)
    elif args.cmd == "backup":
        backup(args.mount, args.output)
    elif args.cmd == "install":
        install(args.bundle, args.mount, args.external_disk, args.backup, args.apply)
    elif args.cmd == "restore":
        restore(args.bundle, args.mount, args.backup, args.apply)

if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, KeyError, TypeError, subprocess.CalledProcessError) as e:
        print(f"STOP: {e}", file=sys.stderr)
        sys.exit(1)
