#!/usr/bin/env python3
"""Isolated NSIS install / upgrade / uninstall verification (TC-NFR-006).

Builds test installers from tools/release/yamd.nsi with APP_NAME changed to
YaMDNfrTest (so HKCU uninstall keys, Software\\YaMDNfrTest, start-menu folder
and desktop shortcut never touch a real YaMD installation), installs with
/S /D=<temp dir>, upgrades in place to a newer build, then runs the silent
uninstaller and checks for leftover files, shortcuts and registry keys.

Before and after, it also verifies that the real HKCU\\Software\\YaMD and
HKCU\\...\\Uninstall\\YaMD values are unchanged.

Usage:
  python tools/verify/m11_install_sandbox.py --nsis <makensis.exe>
      [--base-exe <old yamd.exe>] [--new-exe build-release/bin/yamd.exe]
      [--out out/m11/install_sandbox.json]
"""
import argparse
import hashlib
import json
import os
import shutil
import subprocess
import tempfile
import time
import winreg
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
UNINSTALL_SUB = r"Software\Microsoft\Windows\CurrentVersion\Uninstall"


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def reg_get(subkey, value_name):
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, subkey, 0, winreg.KEY_READ) as k:
            return winreg.QueryValueEx(k, value_name)[0]
    except FileNotFoundError:
        return None


def reg_all_values(subkey):
    vals = {}
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, subkey, 0, winreg.KEY_READ) as k:
            i = 0
            while True:
                try:
                    name, val, _ = winreg.EnumValue(k, i)
                    vals[name] = val
                    i += 1
                except OSError:
                    break
    except FileNotFoundError:
        return None
    return vals


def reg_key_exists(subkey):
    try:
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, subkey, 0, winreg.KEY_READ):
            return True
    except FileNotFoundError:
        return False


def make_staging(dst, exe_path):
    if dst.exists():
        shutil.rmtree(dst)
    dst.mkdir(parents=True)
    shutil.copyfile(exe_path, dst / "yamd.exe")
    dll_candidates = [
        ROOT / "out/release/staging/vcruntime140.dll",
        Path(os.environ.get("SystemRoot", r"C:\Windows")) / r"System32\vcruntime140.dll",
    ]
    for c in dll_candidates:
        if c.exists():
            shutil.copyfile(c, dst / "vcruntime140.dll")
            break
    shutil.copyfile(ROOT / "README.md", dst / "README.md")
    shutil.copyfile(ROOT / "LICENSE", dst / "LICENSE")
    tp_candidates = [ROOT / "THIRD_PARTY.md", ROOT / "tools/release/THIRD_PARTY.md",
                     ROOT / "out/release/staging/THIRD_PARTY.md"]
    if not any(tp_candidates):
        for p in ROOT.glob("**/THIRD_PARTY.md"):
            if "build" not in p.parts and "out" not in p.parts:
                tp_candidates.append(p)
                break
    for t in tp_candidates:
        if t and Path(t).exists():
            shutil.copyfile(t, dst / "THIRD_PARTY.md")
            break
    return dst


def build_installer(nsis, template_text, work, staging, out_dir, name, version):
    import re
    text = template_text
    text = text.replace('!define APP_NAME "YaMD"', '!define APP_NAME "YaMDNfrTest"')
    s_dir = str(staging).replace("\\", "/")
    o_dir = str(out_dir).replace("\\", "/")
    text = re.sub(r"(?m)^!define APP_VERSION .*$", f'!define APP_VERSION "{version}"', text)
    text = re.sub(r"(?m)^!define STAGING .*$", f'!define STAGING "{s_dir}"', text)
    text = re.sub(r"(?m)^!define OUTDIR .*$", f'!define OUTDIR "{o_dir}"', text)
    text = re.sub(
        r"(?m)^!define UNINSTALL_KEY .*$",
        lambda _: r'!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\YaMDNfrTest"',
        text,
    )
    # Safety guard: never build an installer that can touch the real uninstall key.
    if r'"Software\Microsoft\Windows\CurrentVersion\Uninstall\YaMD"' in text:
        raise RuntimeError("refusing to build test installer containing real YaMD uninstall key")
    nsi_path = work / f"{name}.nsi"
    nsi_path.write_text(text, encoding="utf-8-sig")
    out_dir.mkdir(parents=True, exist_ok=True)
    log_path = work / f"{name}-makensis.log"
    p = subprocess.run([str(nsis), "/INPUTCHARSET", "UTF8", "/V2", str(nsi_path)],
                       capture_output=True, text=True, encoding="utf-8", errors="replace")
    log_path.write_text(p.stdout + "\n" + p.stderr, encoding="utf-8")
    produced = sorted(out_dir.glob("*.exe"))
    if p.returncode != 0 or len(produced) != 1 or not produced[0].exists():
        raise RuntimeError(f"makensis failed for {name} rc={p.returncode}: {p.stdout[-600:]} {p.stderr[-600:]}")
    return produced[0]


def tree_files(path):
    p = Path(path)
    if not p.exists():
        return []
    return sorted(str(f.relative_to(p)) for f in p.rglob("*") if f.is_file())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--nsis", required=True)
    ap.add_argument("--base-exe", default=os.path.join(
        os.environ.get("LOCALAPPDATA", ""), r"Programs\YaMD\yamd.exe"))
    ap.add_argument("--new-exe", default=str(ROOT / "build-release/bin/yamd.exe"))
    ap.add_argument("--out", default="out/m11/install_sandbox.json")
    args = ap.parse_args()

    base_exe = Path(args.base_exe)
    new_exe = Path(args.new_exe).resolve()
    nsis = Path(args.nsis).resolve()
    template_text = (ROOT / "tools/release/yamd.nsi").read_text(encoding="utf-8")
    out_json = (ROOT / args.out).resolve()
    out_json.parent.mkdir(parents=True, exist_ok=True)

    base_sha_before = sha256(base_exe)
    new_sha = sha256(new_exe)
    user_real_before = {
        "Software\\YaMD": reg_all_values(r"Software\YaMD"),
        "Uninstall\\YaMD": reg_all_values(UNINSTALL_SUB + r"\YaMD"),
    }

    work = Path(tempfile.mkdtemp(prefix="yamd-nfr-inst-"))
    inst_dir = work / "install"
    sm_dir = Path(os.environ["APPDATA"]) / "Microsoft/Windows/Start Menu/Programs/YaMDNfrTest"
    desk_lnk = Path(os.environ.get("USERPROFILE", "")) / "Desktop/YaMDNfrTest.lnk"
    checks = []
    errors = []

    def check(name, ok, detail=""):
        checks.append({"name": name, "pass": bool(ok), "detail": detail})
        if not ok:
            errors.append(name)
        print(f"{'PASS' if ok else 'FAIL'} {name} {detail}", flush=True)

    installer_a = installer_b = None
    try:
        staging_a = make_staging(work / "staging-a", base_exe)
        staging_b = make_staging(work / "staging-b", new_exe)
        out_a = build_installer(nsis, template_text, work, staging_a, work / "pkg-a", "YaMDNfrTest-a", "0.3.6")
        out_b = build_installer(nsis, template_text, work, staging_b, work / "pkg-b", "YaMDNfrTest-b", "0.3.7")
        installer_a, installer_b = out_a, out_b
        check("nsis installers built", out_a.exists() and out_b.exists(),
              f"setup size A={out_a.stat().st_size} B={out_b.stat().st_size}")

        # Clean install A
        pa = subprocess.run([str(out_a), "/S", f"/D={inst_dir}"], timeout=120)
        time.sleep(2)
        check("clean install exit 0", pa.returncode == 0, f"rc={pa.returncode}")
        check("install files present", (inst_dir / "yamd.exe").exists()
              and (inst_dir / "Uninstall.exe").exists(),
              f"files={tree_files(inst_dir)}")
        check("installed exe sha256 matches base", sha256(inst_dir / "yamd.exe") == base_sha_before)
        check("registry DisplayVersion=0.3.6 after clean install",
              reg_get(UNINSTALL_SUB + r"\YaMDNfrTest", "DisplayVersion") == "0.3.6")
        check("registry HKCU Software\\YaMDNfrTest InstallDir",
              Path(str(reg_get(r"Software\YaMDNfrTest", "InstallDir") or "")).resolve() == inst_dir.resolve())
        lnk_a = sm_dir / "YaMDNfrTest.lnk"
        check("start menu shortcut created in isolated folder", lnk_a.exists(), str(lnk_a))
        vr = subprocess.run([str(inst_dir / "yamd.exe"), "--version"], capture_output=True,
                            text=True, timeout=20)
        check("installed yamd.exe --version runs", vr.returncode == 0 and "YaMD" in vr.stdout,
              vr.stdout.strip())

        # Upgrade to B in place (same /D path, /S)
        pb = subprocess.run([str(out_b), "/S", f"/D={inst_dir}"], timeout=120)
        time.sleep(2)
        check("upgrade exit 0", pb.returncode == 0, f"rc={pb.returncode}")
        check("upgraded yamd.exe sha256 matches new build",
              sha256(inst_dir / "yamd.exe") == new_sha and new_sha != base_sha_before)
        check("registry DisplayVersion updated to 0.3.7",
              reg_get(UNINSTALL_SUB + r"\YaMDNfrTest", "DisplayVersion") == "0.3.7")
        vr2 = subprocess.run([str(inst_dir / "yamd.exe"), "--version"], capture_output=True,
                             text=True, timeout=20)
        check("upgraded yamd.exe --version runs", vr2.returncode == 0 and "YaMD" in vr2.stdout,
              vr2.stdout.strip())

        # Silent uninstall
        uninst = inst_dir / "Uninstall.exe"
        pu = subprocess.run([str(uninst), "/S"], timeout=120)
        # NSIS uninstaller forks a copy in %TEMP% to delete itself; poll for completion
        deadline = time.time() + 30
        while time.time() < deadline:
            left = tree_files(inst_dir)
            if not left and not reg_key_exists(UNINSTALL_SUB + r"\YaMDNfrTest"):
                break
            time.sleep(1)
        time.sleep(3)
        left_files = tree_files(inst_dir)
        check("uninstall exit 0", pu.returncode == 0, f"rc={pu.returncode}")
        check("no leftover files in install dir", len(left_files) == 0,
              f"leftover={left_files[:10]} dir_exists={inst_dir.exists()}")
        check("install dir removed or empty", not inst_dir.exists(), f"exists={inst_dir.exists()}")
        check("start menu folder removed", not sm_dir.exists(), str(sm_dir))
        check("desktop shortcut absent", not desk_lnk.exists(), str(desk_lnk))
        check("registry uninstall key removed",
              not reg_key_exists(UNINSTALL_SUB + r"\YaMDNfrTest"))
        check("registry Software\\YaMDNfrTest removed", not reg_key_exists(r"Software\YaMDNfrTest"))

        user_real_after = {
            "Software\\YaMD": reg_all_values(r"Software\YaMD"),
            "Uninstall\\YaMD": reg_all_values(UNINSTALL_SUB + r"\YaMD"),
        }
        check("user's real YaMD HKCU entries unchanged", user_real_before == user_real_after,
              f"before={user_real_before} after={user_real_after}")
        check("base exe untouched", sha256(base_exe) == base_sha_before)
    except Exception as exc:  # noqa: BLE001
        errors.append(f"exception: {exc}")
        check("exception-free execution", False, repr(exc))
    finally:
        shutil.rmtree(work, ignore_errors=True)
        out_json.write_text(json.dumps({
            "pass": len(errors) == 0, "errors": errors, "checks": checks,
            "install_dir_used": str(inst_dir), "namespace": "YaMDNfrTest",
        }, ensure_ascii=False, indent=2), encoding="utf-8")
        print(f"INSTALL_SANDBOX {'PASS' if not errors else 'FAIL'} checks={len(checks)} errors={errors}")


if __name__ == "__main__":
    raise SystemExit(main())
