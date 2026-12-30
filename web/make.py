"""Builds docs/index.html, the web flasher, from page.js, template.html and firmware/.

Run "npm install" here once, then "python make.py".
"""
import base64
import json
import pathlib
import subprocess

here = pathlib.Path(__file__).resolve().parent
root = here.parent
builds = {}
for chip, version, bootloader in (("ESP32-S3", "v2", 0x0), ("ESP32", "v1", 0x1000)):
    parts = ((bootloader, "bootloader"), (0x8000, "partitions"), (0xE000, "boot_app0"), (0x10000, "app"))
    builds[chip] = {
        "name": f"ESP32-DIV {version}",
        "parts": [
            {"address": address, "data": base64.b64encode((root / "firmware" / version / f"{name}.bin").read_bytes()).decode()}
            for address, name in parts
        ],
    }
bundle = """
import { build } from "esbuild";
const out = await build({ entryPoints: ["page.js"], bundle: true, minify: true, format: "esm",
                          target: "chrome100", charset: "ascii", write: false });
process.stdout.write(out.outputFiles[0].text);
"""
script = subprocess.run(["node", "--input-type=module", "-e", bundle], cwd=here, check=True,
                        capture_output=True, text=True, encoding="utf-8").stdout
script = script.replace("</script", "<\\/script")
page = (here / "template.html").read_text(encoding="utf-8")
page = page.replace("__FW__", json.dumps(builds)).replace("__JS__", script)
(root / "docs" / "index.html").write_text(page, encoding="utf-8", newline="\n")
print("Wrote docs/index.html,", len(page), "characters")
