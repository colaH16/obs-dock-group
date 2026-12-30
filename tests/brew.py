"""Local Homebrew integration test for macOS. Only simulated OBS processes."""
import hashlib
import json
import os
from pathlib import Path
import plistlib
import pwd
import re
import shutil
import signal
import subprocess as sp
import sys
import tempfile
import time

if not __debug__ or len(sys.argv) != 2 or os.geteuid() == 0:
    sys.exit("Run python3 tests/brew.py BUILD_DIR as a normal user with assertions enabled")
build = Path(sys.argv[1]).resolve(strict=True)
repo = Path(__file__).resolve().parents[1]
lab = Path(tempfile.mkdtemp(prefix="odg-lab-", dir="/private/tmp"))
print(lab, flush=True)
prefix, home = lab / "brew", lab / "home"
tap = prefix / "Library/Taps/odglab/homebrew-test"
brew = prefix / "bin/brew"
plugin = "OBSDockWindow.plugin"
helper = "OBSDockGroupUpgrade.app"
target = home / "Library/Application Support/obs-studio/plugins" / plugin
token = "obs-dock-group@dev"
name = "odglab/test/" + token
room = prefix / "Caskroom" / token
receipt = room / ".metadata/INSTALL_RECEIPT.json"
events = home / "events"
env = dict(HOME=str(home), USER=pwd.getpwuid(os.getuid()).pw_name, PATH="/usr/bin:/bin:/usr/sbin:/sbin",
           SHELL="/bin/bash", LANG="en_US.UTF-8", TMPDIR=str(lab/"temp"),
           HOMEBREW_TEMP=str(lab/"temp"), HOMEBREW_CACHE=str(lab/"cache"), HOMEBREW_LOGS=str(lab/"logs"))
for flag in ("AUTO_UPDATE", "ANALYTICS", "INSTALL_FROM_API", "INSTALL_CLEANUP",
             "INSTALLED_DEPENDENTS_CHECK", "AUTOREMOVE", "ENV_HINTS"):
    env["HOMEBREW_NO_" + flag] = "1"


def command(*args, cwd=lab):
    return sp.check_output(args, cwd=cwd, env=env, text=True, stderr=sp.STDOUT).strip()


def init(path):
    command("git", "init", "-q", "-b", "main", path)
    command("git", "-C", path, "remote", "add", "origin", path.as_uri())
    command("git", "-C", path, "config", "user.name", "Test")
    command("git", "-C", path, "config", "user.email", "test@example.invalid")


def setup():
    for p in (home, prefix, lab/"temp", lab/"logs", lab/"cache"):
        p.mkdir()
    (home/".odg-fixture").touch()
    # Never execute the host's brew. Copy tracked sources and the portable interpreter.
    host = Path("/opt/homebrew")
    print(command("git", "-C", host, "rev-parse", "HEAD"), flush=True)
    command("git", "-C", host, "archive", "-o", lab/"src.tar", "HEAD", "Library/Homebrew", "bin/brew")
    command("tar", "-xf", lab/"src.tar", cwd=prefix)
    ruby = Path("Library/Homebrew/vendor/portable-ruby")
    shutil.copytree(host/ruby, prefix/ruby, symlinks=True)
    init(prefix)
    for kind in ("core", "cask"):
        local = prefix / "Library/Taps/homebrew" / ("homebrew-" + kind)
        init(local)
        (local/("Formula" if kind == "core" else "Casks")).mkdir()
        command("git", "-C", local, "commit", "-qm", "Empty fixture", "--allow-empty")
    init(tap)
    (tap/"Casks").mkdir()
    assert brew.resolve().is_relative_to(prefix)
    for arg, expected in (("--prefix", prefix), ("--caskroom", prefix/"Caskroom")):
        assert command(brew, arg).splitlines()[-1] == str(expected)
    assert command(brew, "ruby", "-e", "puts Dir.home").splitlines()[-1] == str(home)


def stage(number, broken=False):
    temp = lab / str(number)
    temp.mkdir()
    for bundle in (plugin, helper):
        shutil.copytree(build/bundle, temp/bundle)
        info = temp/bundle/"Contents/Info.plist"
        command("plutil", "-replace", "CFBundleVersion", "-string", str(number), info)
    exe = temp/helper/"Contents/MacOS/OBSDockGroupUpgrade"
    shutil.copyfile(build/"fixture-helper", exe)
    assert exe.read_bytes() != (build/helper/"Contents/MacOS/OBSDockGroupUpgrade").read_bytes()
    assert "AppKit" not in command("otool", "-L", exe)
    for bundle in (plugin, helper):
        command("codesign", "--force", "--sign", "-", "--timestamp=none", temp/bundle)
        command("codesign", "--verify", "--strict", temp/bundle)
    archive = lab/f"obs-dock-group-0.1.0-{number}-arm64.zip"
    command("zip", "-qr", archive, plugin, helper, cwd=temp)
    for channel, suffix in (("dev", "@dev"), ("stable", "")):
        code = command(sys.executable, repo/"packaging/render.py", archive, "--channel", channel, "--team-id", "TESTTEST01")
        assert hashlib.sha256(archive.read_bytes()).hexdigest() in code
        code, n = re.subn(r'url "https://[^"]+"', 'url "' + archive.as_uri() + '"', code)
        assert n == 1
        # Use only the locally compiled test driver. A downloaded, ad-hoc
        # signed helper cannot be launched under normal Gatekeeper policy.
        # Keep the staged fixture in the ZIP and verify the launch path.
        team = ' and anchor apple generic and certificate leaf[subject.OU] = "TESTTEST01"'
        assert code.count(team) == 1
        code = code.replace(team, "")  # Test bundles have ad-hoc signatures.
        driver = json.dumps(str(build/"fixture-helper"))
        assert code.count("      file.to_s") == 1
        code = code.replace("      file.to_s", '      executable == "OBSDockGroupUpgrade" ? ' + driver + ' : file.to_s')
        code = code.replace('    require "json"', '    ENV["HOME"] = ' + json.dumps(str(home)) + '\n    require "json"')
        code = code.replace("[target.to_s]", "[target.to_s, " + json.dumps(str(home)) + "]")
        if broken:
            trigger = '  postflight_steps do\n    run "/bin/sh", args: ["-c", "echo Injected failure >&2 && exit 1"]\n  end\n\n'
            code = code.replace("  caveats ", trigger + "  caveats ")
        (tap/"Casks"/("obs-dock-group" + suffix + ".rb")).write_text(code + "\n")
    command("git", "-C", tap, "add", "Casks")
    command("git", "-C", tap, "commit", "-qm", str(number))


def state(value):
    (home/"next").write_text(value)
    (home/"next").replace(home/"state")


def trace():
    return [line.split()[1] for line in events.read_text().splitlines()]


def start(label, value, *args):
    print(label, flush=True)
    state(value)
    events.write_text("")
    with (lab/label).open("w") as out:
        return sp.Popen([brew, *args], cwd=lab, env=env, stdout=out, stderr=sp.STDOUT, start_new_session=True)


def wait_for(p, event, count=1):
    for _ in range(450):
        if trace().count(event) >= count:
            return
        if p.poll() is not None:
            break
        time.sleep(.1)
    raise RuntimeError((p.args, p.poll(), event, trace()))


def done(p, ok=True, quits=0, opens=0):
    try:
        rc = p.wait(timeout=60)
    finally:
        if p.poll() is None:
            os.killpg(p.pid, signal.SIGINT)
    times = [line.split() for line in events.read_text().splitlines()]
    print(rc, trace(), flush=True)
    assert (rc == 0) == ok and trace().count("quit") == quits and trace().count("open") == opens
    for (a, x), (b, y) in zip(times, times[1:]):
        if x == y and x in ("off", "idle"):
            assert int(b)-int(a) >= (1000 if x == "off" else 2000)
    with (lab/"trace").open("a") as f:
        f.write(str(p.args[1:]) + "\n" + events.read_text())


def installed(number):
    info = plistlib.loads((target/"Contents/Info.plist").read_bytes())
    assert info["CFBundleVersion"] == str(number)
    assert json.loads(receipt.read_text())["source"]["version"] == "0.1.0," + str(number)
    command("codesign", "--verify", "--strict", target)
    return (receipt.read_bytes(), [(x.relative_to(target), hashlib.sha256(x.read_bytes()).digest())
                                  for x in sorted(target.rglob("*")) if x.is_file()])


def test():
    setup()
    stage(101)
    install = ("install", "--cask", name)
    upgrade = ("upgrade", "--cask", token)
    done(start("unknown-install", "unknown", *install), False)
    assert not target.exists() and "unknown" in trace()
    done(start("active-install", "busy", *install), False)
    assert not target.exists() and "busy" in trace()
    target.mkdir(parents=True, exist_ok=True)
    (target/"manual").touch()
    done(start("collision", "off", *install), False)
    assert (target/"manual").exists()
    target.rename(lab/"manual")
    done(start("install", "off", *install))
    done(start("fetch", "off", "fetch", "--cask", name))
    before = installed(101)
    done(start("channels", "off", "install", "--cask", name.removesuffix("@dev")), False)
    assert installed(101) == before
    stage(102)
    exe = room/"0.1.0,101"/helper/"Contents/MacOS/OBSDockGroupUpgrade"
    backup = lab/"saved-helper"
    exe.rename(backup)
    done(start("missing", "busy", *upgrade), False)
    assert not trace() and installed(101) == before
    exe.symlink_to(backup)
    done(start("link", "busy", *upgrade), False)
    assert not trace() and installed(101) == before
    exe.unlink()
    shutil.copyfile(backup, exe)
    exe.chmod(0o600)
    done(start("permissions", "busy", *upgrade), False)
    assert not trace() and installed(101) == before
    exe.chmod(0o755)
    with exe.open("r+b") as f:
        f.seek(4096)
        f.write(b"tampered")
    done(start("tamper", "busy", *upgrade), False)
    assert not trace() and installed(101) == before
    backup.replace(exe)
    done(start("invalid", "invalid", *upgrade), False)
    assert "Invalid OBS guard response" in (lab/"invalid").read_text() and installed(101) == before
    p = start("cancel", "busy", *upgrade)
    wait_for(p, "busy", 3)
    assert installed(101) == before and "quit" not in trace()
    os.killpg(p.pid, signal.SIGINT)
    done(p, False)
    assert installed(101) == before
    p = start("all", "busy", "upgrade")
    for value in ("busy", "stale", "multiple", "idle"):
        state(value)
        wait_for(p, value, 2 if value == "busy" else 1)
        assert installed(101) == before and "quit" not in trace()
    wait_for(p, "quit")
    wait_for(p, "idle", 5)
    assert installed(101) == before
    state("off")
    wait_for(p, "off")
    state("idle")
    wait_for(p, "idle", 7)
    assert installed(101) == before
    state("off")
    done(p, quits=1, opens=1)
    installed(102)
    stage(103)
    p = start("manual-close", "busy", *upgrade)
    wait_for(p, "busy", 2)
    state("off")
    done(p, opens=1)
    before = installed(103)
    stage(104, broken=True)
    p = start("rollback", "busy", *upgrade)
    wait_for(p, "busy")
    state("off")
    done(p, False)
    assert "Injected failure" in (lab/"rollback").read_text()
    assert "previous signed build and receipt restored" in (lab/"rollback").read_text()
    assert installed(103) == before
    stage(105)
    done(start("initial-off", "off", *upgrade))
    installed(105)
    stage(106)
    (home/"fail-open").touch()
    p = start("no-quit", "idle", *upgrade, "--no-quit")
    wait_for(p, "idle", 3)
    state("off")
    done(p, opens=1)
    assert "wait" in trace() and "reopen OBS" in (lab/"no-quit").read_text()
    installed(106)
    (home/"fail-open").unlink()
    p = start("reinstall", "stale", "reinstall", "--cask", token)
    wait_for(p, "stale")
    state("off")
    done(p)
    installed(106)
    p = start("uninstall", "busy", "uninstall", "--cask", token)
    wait_for(p, "busy")
    state("off")
    done(p)
    assert not target.exists() and not receipt.exists()
    stable = name.removesuffix("@dev")
    done(start("switch", "off", "install", "--cask", stable))
    assert target.is_dir() and not receipt.exists()
    done(start("remove-stable", "off", "uninstall", "--cask", stable))
    assert not target.exists()
    done(start("switch-back", "off", *install))
    installed(106)
    done(start("remove-again", "off", "uninstall", "--cask", token))
    assert not target.exists()
    print("PASS", flush=True)


test()
