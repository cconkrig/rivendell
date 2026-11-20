#!/usr/bin/env python3
"""Validate the built Debian delivery's versions and internal dependencies."""
import re
import subprocess
import sys
from email.parser import Parser
from pathlib import Path


def main():
    if len(sys.argv) < 2:
        raise ValueError("pass all seven delivery .deb files")
    expected = {
        "rivendell": None,
        "rivendell-dev": "rivendell-webapi",
        "rivendell-importers": "rivendell",
        "rivendell-opsguide": None,
        "rivendell-select": "rivendell",
        "rivendell-webapi": None,
        "rivendell-webget": "rivendell",
    }
    packages = {}
    for filename in sys.argv[1:]:
        path = Path(filename)
        control = Parser().parsestr(subprocess.check_output(
            ["dpkg-deb", "-f", str(path)], text=True))
        name = control["Package"]
        if name not in expected or name in packages:
            raise ValueError("unexpected or duplicate package: " + str(name))
        packages[name] = control
    if set(packages) != set(expected):
        raise ValueError("delivery is missing packages: " +
                         ", ".join(sorted(set(expected) - set(packages))))
    version = packages["rivendell"]["Version"]
    for name, dependency in expected.items():
        control = packages[name]
        if control["Version"] != version:
            raise ValueError(name + " has a different package version")
        if dependency:
            pattern = r"(?:^|,)\s*" + re.escape(dependency) + r"\s*\(=\s*([^\)]+)\)"
            match = re.search(pattern, control.get("Depends", ""))
            if not match or match.group(1).strip() != version:
                raise ValueError(name + " does not require " + dependency +
                                 " (= " + version + ")")
    print("PASS: all seven packages and their internal dependencies use " + version)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, subprocess.CalledProcessError) as error:
        print("FAIL: " + str(error), file=sys.stderr)
        sys.exit(1)
