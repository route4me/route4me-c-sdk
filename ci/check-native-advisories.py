#!/usr/bin/env python3
"""Check every native release that CI downloads against the OSV database.

Reads the download URLs from the build files, so a version update needs no
change here. Fails if a release has a known advisory, if a download is not
listed in RELEASES, or if a lookup does not finish.
"""
import http.client
import json
import pathlib
import re
import subprocess
import sys
import tempfile
import time
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parent.parent
BUILD_FILES = [*ROOT.glob(".github/workflows/*.y*ml"), *ROOT.glob("ci/**/*.sh")]
# Every web address counts as a download, so a new one cannot be missed.
DOWNLOAD = re.compile(r"https?://[^\s\"'<>;|&()`\\\]]+")

# Download URL -> source repository and release tag. "*" matches a date suffix.
RELEASES = [
    (r"^https://curl\.se/download/curl-(\d+)\.(\d+)\.(\d+)\.tar", "https://github.com/curl/curl", r"curl-\1_\2_\3"),
    (r"^https://s3\.amazonaws\.com/json-c_releases/releases/json-c-([\d.]+)\.tar", "https://github.com/json-c/json-c", r"json-c-\1-*"),
    (r"^https://cmocka\.org/files/[\d.]+/cmocka-([\d.]+)\.tar", "https://gitlab.com/cmocka/cmocka.git", r"cmocka-\1"),
    (r"^https://github\.com/Kitware/CMake/releases/download/(v[\d.]+)/", "https://github.com/Kitware/CMake", r"\1"),
    (r"^https://codeload\.github\.com/open-source-parsers/jsoncpp/tar\.gz/refs/tags/([\d.]+)$", "https://github.com/open-source-parsers/jsoncpp", r"\1"),
]


def release_commits(url):
    for pattern, repository, tag in RELEASES:
        match = re.search(pattern, url)
        if match:
            ref = "refs/tags/" + match.expand(tag)
            break
    else:
        raise LookupError("this address is not listed in RELEASES. Add its source repository there.")
    output = subprocess.run(["git", "ls-remote", repository, ref, ref + "^{}"],
                            check=True, capture_output=True, text=True, timeout=20).stdout
    tags = dict(reversed(line.split("\t")) for line in output.splitlines())
    names = {name.removesuffix("^{}") for name in tags}
    if len(names) != 1:
        raise LookupError(f"expected one release tag for {ref}, found {len(names)}. Check the version and RELEASES.")
    name = names.pop()
    commit = tags.get(name + "^{}", tags[name])
    # OSV often lists only commits on the main branch. Some projects tag a release
    # on a side branch, so also return the commit where that branch starts.
    with tempfile.TemporaryDirectory() as folder:
        subprocess.run(["git", "clone", "--quiet", "--bare", "--filter=tree:0", repository, folder],
                       check=True, capture_output=True, timeout=120)
        start = subprocess.run(["git", "-C", folder, "merge-base", commit, "HEAD"],
                               check=True, capture_output=True, text=True, timeout=20).stdout.strip()
    return {commit, start}


def advisories(commit):
    request = urllib.request.Request("https://api.osv.dev/v1/query", json.dumps({"commit": commit}).encode(),
                                     {"Content-Type": "application/json"})
    with urllib.request.urlopen(request, timeout=20) as response:
        answer = json.load(response)
    if "next_page_token" in answer:
        raise ValueError("incomplete answer")
    return answer.get("vulns", [])


def check(url):
    for attempt in range(3):
        try:
            if any([advisories(commit) for commit in release_commits(url)]):
                return "this release has a known advisory. Update it, or see osv.dev for the details."
            return None
        except LookupError as error:
            return str(error)
        except (OSError, ValueError, http.client.HTTPException, subprocess.SubprocessError) as error:
            problem = f"lookup did not finish ({type(error).__name__}). Rerun this job."
            time.sleep(2 * (attempt + 1))
    return problem


def main():
    urls = sorted({url for path in BUILD_FILES for url in DOWNLOAD.findall(path.read_text())})
    if not urls:
        print("::error::No native downloads found. Update BUILD_FILES or DOWNLOAD.")
        return 1
    failed = False
    for url in urls:
        problem = check(url)
        failed |= problem is not None
        print(f"::error::{url}: {problem}" if problem else f"ok {url}")
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
