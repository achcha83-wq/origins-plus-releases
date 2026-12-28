"""Turn a temporary installer branch into downloads on a source-only tag."""
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile


def run(*args):
    return subprocess.check_output(args).decode().strip()


def verify(tag, digests, draft):
    data = json.loads(run("gh", "release", "view", tag, "--json", "isDraft,assets"))
    if data["isDraft"] != draft or {a["name"]: a["digest"] for a in data["assets"]} != digests:
        raise ValueError("Release does not match the supplied installers")


def publish():
    branch = ("delivery/v" + os.environ["RETRY"] if os.environ["GITHUB_EVENT_NAME"] == "workflow_dispatch"
              else os.environ["GITHUB_REF_NAME"])
    match = re.fullmatch(r"delivery/v([0-9]+\.[0-9]{1,2}\.[0-9]{1,2})", branch)
    if not match:
        raise ValueError("Unexpected delivery branch")
    version = match[1]
    tag = "v" + version
    source = run("git", "rev-parse", "HEAD")
    commit = run("git", "rev-parse", "refs/remotes/origin/" + branch)
    if os.environ["GITHUB_EVENT_NAME"] == "push" and commit != os.environ["GITHUB_SHA"]:
        raise ValueError("Superseded handoff")
    if run("git", "show", "-s", "--format=%P", commit) != source:
        raise ValueError("Delivery must have the current source as its only parent")
    for app in ("webos", "androidtv", "android-phone", "tizen"):
        if json.loads(Path(app, "pkg/appinfo.json").read_text())["version"] != version:
            raise ValueError("Mismatched source version")
    prefix = "Origins-Plus-" + version + "-"
    manifest = prefix + "SHA256.txt"
    names = [prefix + target + ".apk" for target in ("Android-TV", "Mobile-arm64-v8a", "Mobile-armeabi-v7a")]
    names.append(f"tv.stremioorigin.iptv_{version}_arm.ipk")
    names.append(prefix + "Samsung-TV.tpk")
    changes = run("git", "diff", "--name-status", source, commit).splitlines()
    if sorted(changes) != sorted("A\tinstallers/" + name for name in names + [manifest]):
        raise ValueError("Unexpected delivery contents")
    with tempfile.TemporaryDirectory() as temp:
        files, hashes = [], {}
        for name in names + [manifest]:
            file = Path(temp, name)
            data = subprocess.check_output(["git", "show", commit + ":installers/" + name])
            file.write_bytes(data)
            files.append(file)
            hashes[name] = "sha256:" + hashlib.sha256(data).hexdigest()
        if files[-1].read_text() != "".join(f"{hashes[n][7:]}  {n}\n" for n in sorted(names)):
            raise ValueError("Bad checksums")
        url = os.environ["GITHUB_SERVER_URL"] + "/" + os.environ["GITHUB_REPOSITORY"]
        text = Path("README.md").read_text().split("## Download " + version + "\n", 1)[1]
        text = "Choose your installer below.\n" + text.split("## Updates and source")[0]
        for directory in ("webos", "androidtv", "android-phone", "tizen"):
            text = text.replace("](" + directory + "/", f"]({url}/blob/{tag}/{directory}/")
        releases = json.loads(run("gh", "release", "list", "--limit", "100", "--json", "tagName,isDraft"))
        prior = next((r for r in releases if r["tagName"] == tag), None)
        if not prior:
            run("gh", "release", "create", tag, "--target", source, "--draft",
                "--title", "Origins+ " + version, "--notes", text, *files)
        if not prior or prior["isDraft"]:
            verify(tag, hashes, True)
            run("gh", "release", "edit", tag, "--target", source, "--draft=false", "--latest")
        verify(tag, hashes, False)
        ref = "repos/" + os.environ["GITHUB_REPOSITORY"] + "/git/ref"
        if run("gh", "api", ref + "/tags/" + tag, "--jq", ".object.sha") != source:
            raise ValueError("Unexpected release tag")
        if run("gh", "api", ref + "/heads/" + branch, "--jq", ".object.sha") == commit:
            run("gh", "api", "-X", "DELETE", ref + "s/heads/" + branch)
        print(url + "/releases/tag/" + tag)


if __name__ == "__main__":
    publish()
