"""Render one cask locally. Never modifies a tap or publishes an asset."""
import argparse
import hashlib
import pathlib
import plistlib
import re
import zipfile


def render(archive, dev, team):
    if not re.fullmatch(r"[A-Z0-9]{10}", team):
        raise ValueError("Expected Developer ID Team ID")
    with zipfile.ZipFile(archive) as z:
        versions = []
        for name, bundle_id in (("OBSDockWindow.plugin", "app.cola16.obs-dock-window"),
                                ("OBSDockGroupUpgrade.app", "app.cola16.obs-dock-group.upgrade")):
            info = plistlib.loads(z.read(name + "/Contents/Info.plist"))
            if info["CFBundleIdentifier"] != bundle_id:
                raise ValueError("Unexpected bundle identifier")
            versions.append((info["CFBundleShortVersionString"], info["CFBundleVersion"]))
    version, build = versions[0]
    if (versions[0] != versions[1] or not re.fullmatch(r"\d+\.\d+\.\d+", version)
            or not re.fullmatch(r"[1-9]\d*", build)):
        raise ValueError("Mismatched or invalid version/build")
    asset = f"obs-dock-group-{version}-{build}-arm64.zip"
    if archive.name != asset:
        raise ValueError(f"Expected {asset}")
    token = "obs-dock-group"
    fields = dict(KEY="DEV" if dev else "STABLE", TEAM=team, TOKEN=token + ("@dev" if dev else ""), OTHER=token + ("" if dev else "@dev"),
                  TAG="v#{version.csv.first}" + ("-dev.#{version.csv.second}" if dev else ""),
                  ASSET="obs-dock-group-#{version.csv.first}-#{version.csv.second}-arm64.zip",
                  SHA=hashlib.sha256(archive.read_bytes()).hexdigest(), VERSION=version, BUILD=build)
    template = pathlib.Path(__file__).with_name("cask.rb.in").read_text()
    return re.sub(r"@([A-Z]+)@", lambda m: fields[m[1]], template)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=pathlib.Path)
    parser.add_argument("--channel", choices=["dev", "stable"], required=True)
    parser.add_argument("--team-id", required=True)
    args = parser.parse_args()
    print(render(args.archive, args.channel == "dev", args.team_id), end="")
