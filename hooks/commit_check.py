#!/usr/bin/env python3
"""The check before a commit: nothing of the firmware goes into this repository.

  python -I hooks/commit_check.py            (what hooks/pre-commit runs)

It takes the tree as it would be committed (the index, not the working folder), writes it into a folder of its own
and runs open-field's `tools/publish_check.py --strict` on every file of it, with open-field's tools and profiles
taken from the commit open-field.json names. The commit goes through only when the check answers 0: nothing of the
stock firmware found, and no file left unjudged.

The check holds files against your own copy of the firmware, which is never in this repository. Say where it is,
once, in this clone's local settings (they are not committed and do not travel with a clone):

  git config core.hooksPath hooks
  git config openfield.checkout       <your checkout of open-field>
  git config --add openfield.stock    <folder of records made from your own os.ldr>
  git config --add openfield.stock    <folder of records made from your own bootloader.ldr>
  git config openfield.display        <a copy of your own unit's content/display folder>

open-field's `tools/ldr_dump_records.py FILE --out FOLDER` makes a folder of records, and its docs/checking.md has
the rules of the check and what it cannot see. Without these settings a commit is refused: this hook never lets a
commit through unchecked. Each run adds a line to `.git/long-play-check.log`. Standard library only.
"""

import datetime
import io
import json
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile


def git(*words, cwd=None):
    done = subprocess.run(["git"] + list(words), capture_output=True, cwd=cwd)
    if done.returncode:
        raise RuntimeError("git %s: %s" % (" ".join(words), (done.stdout + done.stderr).decode("utf-8", "replace")))
    return done.stdout


def setting(key, every=False):
    done = subprocess.run(["git", "config", "--get-all" if every else "--get", key], capture_output=True, text=True)
    values = [line.strip() for line in done.stdout.split("\n") if line.strip()]
    return values if every else (values[0] if values else "")


def problems_of(checkout, stock, display):
    problems = []
    if not checkout:
        problems.append("no openfield.checkout: your checkout of open-field")
    elif not os.path.isdir(os.path.join(checkout, ".git")):
        problems.append("openfield.checkout names %s, which is no git checkout" % checkout)
    if not stock:
        problems.append("no openfield.stock: the folders of records of your own firmware files")
    problems += ["openfield.stock names %s, which holds no index.json" % folder
                 for folder in stock if not os.path.isfile(os.path.join(folder, "index.json"))]
    if not display:
        problems.append("no openfield.display: a copy of your own unit's content/display folder")
    elif not os.path.isdir(display):
        problems.append("openfield.display names %s, which is no folder" % display)
    return problems


def open_field_tools(checkout, commit, into):
    """open-field's tools/ and profiles/ of the pinned commit, written into a folder: [its profiles]."""
    git("cat-file", "-e", commit + "^{commit}", cwd=checkout)
    data = git("-c", "core.autocrlf=false", "archive", "--format=tar", commit, "--", "tools", "profiles", cwd=checkout)
    with tarfile.open(fileobj=io.BytesIO(data)) as archive:
        archive.extractall(into, **({"filter": "data"} if hasattr(tarfile, "data_filter") else {}))
    folder = os.path.join(into, "profiles")
    return [os.path.join(folder, name) for name in sorted(os.listdir(folder))
            if name.startswith("op1f-") and name.endswith(".json") and not name.endswith("-interfaces.json")]


def main():
    os.chdir(git("rev-parse", "--show-toplevel").decode().strip())
    checkout, stock, display = setting("openfield.checkout"), setting("openfield.stock", every=True), setting("openfield.display")
    problems = problems_of(checkout, stock, display)
    if problems:
        print("long play: the commit is refused, because the check before a commit cannot be made:")
        for problem in problems:
            print("  " + problem)
        print("hooks/commit_check.py says how to set them.")
        return 2
    tree = git("write-tree").decode().strip()
    scratch = tempfile.mkdtemp(prefix="long-play-commit-")
    code = 2
    try:
        staged = os.path.join(scratch, "tree")
        git("checkout-index", "--all", "--force", "--prefix=" + staged.replace("\\", "/") + "/")
        files = sum(len(names) for _folder, _folders, names in os.walk(staged))
        if not files:
            print("long play: nothing is staged")
            return 1
        with open(os.path.join(staged, "open-field.json"), encoding="utf-8") as f:
            commit = json.load(f)["commit"]
        tools = os.path.join(scratch, "open-field")
        profiles = open_field_tools(checkout, commit, tools)
        for folder, _folders, names in os.walk(staged):
            if "profile.json" in names:
                profiles.append(os.path.join(folder, "profile.json"))
        command = [sys.executable, "-I", "-B", os.path.join(tools, "tools", "publish_check.py"), "--strict"]
        for profile in profiles:
            command += ["--profile", profile]
        command += ["--display", display]
        for folder in stock:
            command += ["--stock", folder]
        done = subprocess.run(command + [staged], capture_output=True, text=True, cwd=tools)
        code = done.returncode
        shown = done.stdout.replace(staged + os.sep, "").replace(staged.replace("\\", "/") + "/", "")
        if code:
            print(shown.rstrip())
            print(done.stderr.rstrip())
            print("long play: the commit is refused: the publication check answered %d, and only 0 lets a commit through." % code)
        else:
            print("long play: the publication check answered 0 for the %d files of the tree to be committed." % files)
        log = os.path.join(git("rev-parse", "--git-dir").decode().strip(), "long-play-check.log")
        with open(log, "a", encoding="utf-8") as f:
            f.write("%s tree %s answer %d files %d\n" % (datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"), tree, code, files))
    finally:
        shutil.rmtree(scratch, ignore_errors=True)
    return code


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (RuntimeError, OSError, ValueError, KeyError) as problem:
        print("long play: the commit is refused: %s" % problem)
        sys.exit(2)
