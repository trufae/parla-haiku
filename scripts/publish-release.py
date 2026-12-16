#!/usr/bin/env python3
"""Publish existing successful CI artifacts; never rebuild release binaries."""
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess


def gh(*args):
    return subprocess.check_output(["gh", *map(str, args)], text=True)


manifest = json.loads(Path("docs/releases/publish.json").read_text())
revision = manifest["revision"]
release_revision = os.environ["GITHUB_SHA"]
version = manifest["version"]
assert re.fullmatch(r"[0-9a-f]{40}", revision)
assert re.fullmatch(r"[0-9a-f]{40}", release_revision)
assert re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+", version)
# Tag the publication commit, including its release notes. Only publishing
# metadata may differ from the revision which passed the native runtime tests.
subprocess.run(["git", "diff", "--exit-code", revision, release_revision, "--",
                ".", ":(exclude)docs/**", ":(exclude)README.md",
                ":(exclude).github/workflows/release.yml",
                ":(exclude)scripts/publish-release.py"], check=True)
repository = os.environ["GH_REPO"]
assets = Path("release-assets")
assets.mkdir()
packages = []
targets = (
    ("x86", ".github/workflows/haiku-x86.yml", "parla-haiku-x86",
     f"parla_x86-{version}-2-x86_gcc2.hpkg"),
    ("x86_64", ".github/workflows/haiku.yml", "parla-haiku-x86_64",
     f"parla-{version}-1-x86_64.hpkg"),
    ("linux_x86_64", ".github/workflows/linux.yml", "parla-linux-x86_64",
     f"Parla-{version}-x86_64.AppImage"),
)
for platform, *_ in targets:
    if platform not in manifest["runs"]:
        raise SystemExit(f"Set runs.{platform} in docs/releases/publish.json to a successful workflow run")

for platform, workflow, artifact, filename in targets:
    run_id = int(manifest["runs"][platform])
    run = json.loads(gh("api", f"repos/{repository}/actions/runs/{run_id}"))
    assert run["conclusion"] == "success", f"{platform}: build did not pass"
    build_revision = run["head_sha"]
    # Test/CI-only fixes need not rebuild the other architecture. Verify every
    # application, dependency, resource and build-script input is unchanged.
    subprocess.run(["git", "diff", "--exit-code", build_revision, revision, "--",
                    ".", ":(exclude)docs/**", ":(exclude)README.md",
                    ":(exclude)tests/**", ":(exclude).github/workflows/**",
                    ":(exclude)scripts/publish-release.py"], check=True)
    subprocess.run(["git", "diff", "--exit-code", build_revision, revision,
                    "--", workflow], check=True)
    if platform != "x86":
        assert build_revision == revision, f"{platform}: runtime tests must pass at the release revision"
    assert run["path"] == workflow, f"{platform}: wrong workflow"
    assert run["head_repository"]["full_name"] == repository
    assert run["event"] in ("push", "workflow_dispatch")
    destination = assets / platform
    gh("run", "download", run_id, "--name", artifact, "--dir", destination)
    package = destination / filename
    assert package.stat().st_size > 1_000_000, f"{platform}: missing or truncated package"
    with package.open("rb") as stream:
        header = stream.read(20)
    if platform == "linux_x86_64":
        assert (header[:6] == b"\x7fELF\x02\x01" and header[8:11] == b"AI\x02"
                and header[18:20] == b"\x3e\x00"), "Linux artifact is not an x86-64 type-2 AppImage"
    else:
        assert header[:4] == b"hpkg", f"{platform}: invalid package header"
    packages.append(package)

checksums = assets / "SHA256SUMS"
with checksums.open("w") as sums:
    for package in packages:
        with package.open("rb") as stream:
            digest = hashlib.file_digest(stream, "sha256").hexdigest()
        sums.write(f"{digest}  {package.name}\n")
tag = f"v{version}"
notes = Path(f"docs/releases/{tag}.md")
assert notes.is_file()
uploads = [*packages, checksums]
uploads.extend(sorted((assets / "x86_64").glob("*.png")))
# Upload everything to a draft first, so a published release is never incomplete.
gh("release", "create", tag, *uploads, "--draft", "--prerelease",
   "--target", release_revision, "--title", f"Parla {version} preview",
   "--notes-file", notes)
gh("release", "edit", tag, "--draft=false")
print(gh("release", "view", tag, "--json", "url,assets,isDraft,isPrerelease"))
