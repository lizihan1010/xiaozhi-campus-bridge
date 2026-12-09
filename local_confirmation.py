"""Require a physical click on this Windows computer before opening water."""

import os
import subprocess


SCRIPT = (
    "Add-Type -AssemblyName PresentationFramework; "
    "$result = [System.Windows.MessageBox]::Show($env:CAMPUS_CONFIRM_TEXT, "
    "'Jiangcai Campus Life', 'YesNo', 'Warning'); "
    "if ($result -eq 'Yes') { exit 0 } else { exit 1 }"
)


def approved(message):
    env = os.environ.copy()
    env["CAMPUS_CONFIRM_TEXT"] = message
    try:
        result = subprocess.run(
            ["powershell.exe", "-NoProfile", "-Command", SCRIPT],
            env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60,
            check=False,
        )
    except (OSError, subprocess.TimeoutExpired):
        return False
    return result.returncode == 0

