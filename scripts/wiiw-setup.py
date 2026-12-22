#!/usr/bin/env python3
"""First-run setup wizard for Wii W.

Prepares the system bundles from a Wii U dump with scripts/setup-universal.sh, remembers the
choice, and boots the Wii U Menu. Later runs boot directly unless --setup is given.

Never writes into the dump: the NAND is copied once into the working directory and the bundles
are built into the output directory.
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
DEFAULT_CONFIG = Path(os.environ.get("XDG_CONFIG_HOME", Path.home() / ".config")) / "wiiw" / "config.json"
DEFAULT_DATA = Path(os.environ.get("XDG_DATA_HOME", Path.home() / ".local/share")) / "wiiw"

MINIMAL = ["menu", "hbm", "mii", "set"]


def say(text=""):
    print(text, flush=True)


def gui():
    return not sys.stdin.isatty() or shutil.which("zenity") is not None


def ask_text(prompt, initial="", gui_ok=True):
    if gui_ok and shutil.which("zenity"):
        result = subprocess.run(["zenity", "--entry", f"--text={prompt}", f"--entry-text={initial}"],
                                capture_output=True, text=True)
        return result.stdout.strip() if result.returncode == 0 else ""
    return input(f"{prompt} [{initial}]: ").strip() or initial


def ask_dir(prompt, initial="", gui_ok=True):
    if gui_ok and shutil.which("zenity"):
        result = subprocess.run(["zenity", "--file-selection", "--directory", f"--title={prompt}",
                                 f"--filename={initial or Path.home()}/"], capture_output=True, text=True)
        return result.stdout.strip() if result.returncode == 0 else ""
    return ask_text(prompt, initial, gui_ok=False)


def ask_choice(prompt, choices, gui_ok=True):
    if gui_ok and shutil.which("zenity"):
        args = ["zenity", "--list", f"--text={prompt}", "--column=choice", "--height=240"]
        args += choices
        result = subprocess.run(args, capture_output=True, text=True)
        return result.stdout.strip() if result.returncode == 0 else choices[0]
    for n, choice in enumerate(choices, 1):
        say(f"  {n}) {choice}")
    answer = input(f"{prompt} [1]: ").strip() or "1"
    return choices[int(answer) - 1] if answer.isdigit() and 1 <= int(answer) <= len(choices) else choices[0]


class Setup:
    def __init__(self, args):
        self.args = args
        self.gui = gui() and not args.cli

    # ---- discovery -------------------------------------------------------------------------
    def find(self, dumps):
        found = {"titles": None, "fw_img": None, "otp": Path(self.args.otp) if self.args.otp else None, "region": None}
        for base in [dumps] + list(dumps.parents)[:2]:
            if found["fw_img"] is None:
                hit = next(base.glob("system/title/00050010/*/code/fw.img"), None)
                found["fw_img"] = hit
            if found["otp"] is None:
                hit = next(base.glob("otp.bin"), None)
                found["otp"] = hit
        for base in [dumps / "storage_mlc01" / "sys" / "title", dumps / "sys" / "title"]:
            if base.is_dir():
                found["titles"] = base
                break
        os_title = next(dumps.glob("system/title/00050010/*/code/root.rpx"), None)
        if os_title:
            title_id = os_title.parent.parent.name
            found["region"] = {"0a": "EUR", "09": "JPN/USA", "02": "USA", "03": "JPN"}.get(title_id[-2:], "unknown")
            found["os_title"] = title_id
        return found

    def validate(self, dumps, found):
        ok = True
        say(f"  dump:    {dumps}")
        if found["titles"]:
            say(f"  titles:  {found['titles']}")
        else:
            say("  titles:  MISSING (no storage_mlc01/sys/title or sys/title)")
            ok = False
        say(f"  region:  {found['region'] or 'unknown'}" + (f" (OS title {found.get('os_title')})" if found.get("os_title") else ""))
        say(f"  fw.img:  {found['fw_img'] or 'MISSING'}")
        say(f"  otp.bin: {found['otp'] or 'MISSING (needed only to decrypt fw.img)'}")
        return ok

    # ---- firmware body ---------------------------------------------------------------------
    def firmware(self, dumps, found):
        body = Path(self.args.fw) if self.args.fw else dumps / "fw" / "fw-body.bin"
        if not self.args.fw and not body.is_file() and (REPO / "build/dumps/fw/fw-body.bin").is_file():
            body = REPO / "build/dumps/fw/fw-body.bin"
        if body.is_file():
            return body
        fw_img, otp = found["fw_img"], found["otp"]
        if not (fw_img and otp):
            return None
        if self.args.dry_run:
            say(f"  would decrypt {fw_img} with otp.bin into {body}")
            return body
        body.parent.mkdir(parents=True, exist_ok=True)
        key = otp.read_bytes()[0x90:0xA0].hex()
        with open(body, "wb") as out:
            with open(fw_img, "rb") as image:
                image.seek(0x200)
                subprocess.run(["openssl", "enc", "-d", "-aes-128-cbc", "-K", key,
                                "-iv", "00" * 16, "-nopad"], stdin=image, stdout=out, check=True)
        say(f"  decrypted fw.img -> {body}")
        return body

    # ---- NAND --------------------------------------------------------------------------------
    def nand(self, source):
        work = DEFAULT_DATA / "nand"
        if self.args.nand:
            work = Path(self.args.nand)
        if source.resolve() == work.resolve():
            return work
        if work.is_dir() and any(work.iterdir()):
            say(f"  using existing NAND copy {work}")
            return work
        if self.args.dry_run:
            say(f"  would copy {source} -> {work} (the dump itself is never written)")
            return work
        say(f"  copying NAND {source} -> {work} (about a GB, one time)")
        work.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(["cp", "-a", str(source), str(work)], check=True)
        return work

    # ---- main flow ---------------------------------------------------------------------------
    def wizard(self, config):
        say("== Wii W setup")
        dumps = Path(self.args.dumps or ask_dir("Select your Wii U dump folder (contains storage_mlc01 and system)", config.get("dumps", ""), self.gui))
        if not dumps.is_dir():
            sys.exit(f"wiiw-setup: {dumps}: not a directory")
        say("== Checking the dump")
        found = self.find(dumps)
        if not self.validate(dumps, found):
            sys.exit("wiiw-setup: the dump is incomplete")
        source_nand = Path(self.args.nand_source or config.get("nand_source") or next(
            (d for d in [dumps / "nand", dumps] if (d / "slc").is_dir() or (d / "mlc").is_dir()), dumps))
        if not (source_nand / "slc").is_dir() and not (source_nand / "mlc").is_dir():
            source_nand = Path(ask_dir("Select the NAND folder (slc/ and mlc/)", str(source_nand), self.gui))
        mode = self.args.mode or ask_choice("Install mode", ["minimal", "full"], self.gui)
        body = self.firmware(dumps, found)
        if not body:
            sys.exit("wiiw-setup: no fw.img/otp.bin for the IOSU firmware (pass --fw <fw-body.bin>)")
        nand = self.nand(source_nand)
        out = Path(self.args.out) if self.args.out else Path(config.get("out", REPO / "build" / "recomp"))
        command = [str(REPO / "scripts/setup-universal.sh"), "--mode", mode, "--dumps", str(dumps),
                   "--fw", str(body), "--out", str(out), "--nand", str(nand)]
        say("== Building bundles")
        say("  " + " ".join(command))
        if not self.args.dry_run:
            subprocess.run(command, check=True)
        config = {"dumps": str(dumps), "fw": str(body), "otp": str(found["otp"] or ""),
                  "nand_source": str(source_nand), "nand": str(nand), "out": str(out), "mode": mode,
                  "region": found["region"], "host": str(out / "host" / "cafe")}
        self.save(config)
        return config

    def save(self, config):
        if self.args.dry_run:
            say(f"  would save {DEFAULT_CONFIG}")
            return
        DEFAULT_CONFIG.parent.mkdir(parents=True, exist_ok=True)
        DEFAULT_CONFIG.write_text(json.dumps(config, indent=2) + "\n")
        say(f"  saved {DEFAULT_CONFIG}")

    def build(self, command):
        say("  " + " ".join(command))
        if not self.args.dry_run:
            subprocess.run(command, check=True)

    def ensure_program(self, config):
        """The host and the root and IOSU bundles it loads from beside it."""
        out, host = Path(config["out"]), Path(config.get("host", ""))
        jobs = f"-j{os.cpu_count() or 1}"
        if not host.is_file():
            say("== Building the host")
            self.build(["make", "-f", str(REPO / "runtime/host.mk"), f"HOST={out / 'host'}", jobs])
        rpxrecomp = str(REPO / "target/release/rpxrecomp")
        root_rpx = next(Path(config["dumps"]).glob("system/title/00050010/*/code/root.rpx"), None)
        if not any((out / "root").glob("*.so")) and root_rpx:
            say("== Building root")
            self.build([rpxrecomp, str(root_rpx), "-o", str(out / "root"), "--coreinit", "all"])
        if not (out / "iosu" / "iosu.so").is_file() and config.get("fw"):
            say("== Building IOSU")
            self.build([rpxrecomp, "iosu", config["fw"], "-o", str(out / "iosu")])
        return host

    def boot(self, config):
        host = self.ensure_program(config)
        if not host.is_file() and not self.args.dry_run:
            sys.exit(f"wiiw-setup: {host}: host build failed")
        env = dict(os.environ, RECOMP_NAND=config["nand"], RECOMP_BUNDLES=str(Path(config["out"]) / "bundles"))
        command = [str(host)]
        say("== Ready! Booting the Wii U Menu")
        if self.args.dry_run or self.args.no_boot:
            say("  would run: " + " ".join(command) + f"  (RECOMP_NAND={env['RECOMP_NAND']})")
            return
        os.execvpe(command[0], command, env)

    def run(self):
        config = {}
        if DEFAULT_CONFIG.is_file():
            config = json.loads(DEFAULT_CONFIG.read_text())
        if self.args.setup or not config:
            config = self.wizard(config)
        else:
            say(f"== Using {DEFAULT_CONFIG}: {config.get('dumps')} ({config.get('mode')})")
        self.boot(config)


def main():
    parser = argparse.ArgumentParser(description="Wii W first-run setup and launcher")
    parser.add_argument("--setup", action="store_true", help="rerun the setup wizard")
    parser.add_argument("--cli", action="store_true", help="ask in the terminal instead of zenity")
    parser.add_argument("--dry-run", action="store_true", help="print what would happen")
    parser.add_argument("--no-boot", action="store_true", help="do not start the Menu")
    parser.add_argument("--dumps")
    parser.add_argument("--fw")
    parser.add_argument("--otp", help="otp.bin, to decrypt fw.img")
    parser.add_argument("--out")
    parser.add_argument("--nand", help="working NAND directory")
    parser.add_argument("--nand-source", help="the dump's NAND, copied to the working directory")
    parser.add_argument("--mode", choices=["minimal", "full"])
    Setup(parser.parse_args()).run()


if __name__ == "__main__":
    main()
