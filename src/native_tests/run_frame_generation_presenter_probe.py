#!/usr/bin/env python3
"""Build and run the owner-started standalone native port display timing probe."""
import datetime
import hashlib
import json
import os
from pathlib import Path
import platform
import subprocess
import sys


def main():
    stamp = datetime.datetime.now(datetime.timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    output = Path("/tmp") / ("d90-presenter-" + stamp)
    output.mkdir()
    source = Path(__file__).resolve().with_name("frame_generation_presenter_probe.mm")
    binary = output / "presenter-probe"
    metadata = {"source": str(source), "result_directory": str(output),
                "source_sha256": hashlib.sha256(source.read_bytes()).hexdigest(),
                "platform": platform.platform(), "started_utc": stamp,
                "ssh_session": bool(os.environ.get("SSH_CONNECTION"))}
    (output / "metadata.json").write_text(json.dumps(metadata, indent=2) + "\n")
    print("Results:", output, flush=True)
    print("Keep the probe window visible and active until it closes (about 20 seconds).",
          flush=True)
    command = ["xcrun", "clang++", "-std=c++17", "-fobjc-arc",
               "-mmacosx-version-min=26.0", str(source), "-framework", "Cocoa",
               "-framework", "Metal", "-framework", "QuartzCore",
               "-framework", "CoreGraphics", "-o", str(binary)]
    build = subprocess.run(command, text=True, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT)
    (output / "build.log").write_text(build.stdout)
    if build.returncode:
        print(build.stdout)
        return build.returncode
    with (output / "results.log").open("w") as log:
        process = subprocess.Popen([str(binary), str(output / "samples.csv")],
                                   text=True, stdout=subprocess.PIPE,
                                   stderr=subprocess.STDOUT)
        try:
            for line in process.stdout:
                print(line, end="", flush=True)
                log.write(line)
                log.flush()
            code = process.wait()
        except KeyboardInterrupt:
            process.terminate()
            process.wait()
            code = 130
    metadata["exit_code"] = code
    (output / "metadata.json").write_text(json.dumps(metadata, indent=2) + "\n")
    print("Saved results:", output)
    return code


if __name__ == "__main__":
    sys.exit(main())
