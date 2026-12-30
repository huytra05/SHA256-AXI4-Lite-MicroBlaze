"""Check repository consistency and, optionally, a UART test run. No third-party packages."""
import argparse
import hashlib
import json
import re
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
RELEASE = ROOT / "release"


def require(valid, message):
    if not valid:
        raise SystemExit("FAIL: " + message)


def check_design():
    ip = ROOT / "rtl/sha_lite_ip_1_0"
    xml = ET.parse(ip / "component.xml")
    require(xml.findtext("./{*}version") == "1.3" and
            xml.findtext(".//{*}coreRevision") == "3", "IP version")
    paths = {n.text for n in xml.findall(".//{*}file/{*}name")}
    require(len([p for p in paths if p.endswith((".v", ".sv"))]) == 13, "RTL count")
    for path in paths:
        require((ip / path).is_file(), "missing IP file " + path)
    for name in ("sha_soc", "sha_axi_vip_bd"):
        bd = ROOT / "vivado/bd" / name / (name + ".bd")
        design = json.loads(bd.read_text(encoding="utf-8"))["design"]
        sha = design["components"]["sha_lite_ip_0"]
        require((sha["vlnv"], sha["ip_revision"]) ==
                ("xilinx.com:user:sha_lite_ip:1.3", "3"), name + " IP version")
        for ref in re.findall(r'"xci_path":\s*"([^"]+)"', json.dumps(design)):
            path = json.loads('"' + ref + '"').replace("\\", "/")
            require((bd.parent / path).is_file(), "missing XCI " + path)
        if name == "sha_soc":
            seg = design["addressing"]["/microblaze_0"]["address_spaces"]["Data"]["segments"]
            require(int(seg["SEG_sha_lite_ip_0_S00_AXI_reg"]["offset"], 0) == 0x44A00000,
                    "SHA address")
            require(int(seg["SEG_axi_uartlite_0_Reg"]["offset"], 0) == 0x40600000,
                    "UART address")
    print("PASS: IP 1.3 rev. 3, 13 RTL files, both block designs and SoC addresses")


def check_release():
    sums = (RELEASE / "SHA256SUMS.txt").read_text().splitlines()
    require(len(sums) == 4, "release manifest")
    for line in sums:
        expected, name = line.split()
        require(hashlib.sha256((RELEASE / name).read_bytes()).hexdigest() == expected, name)
    with zipfile.ZipFile(RELEASE / "sha_soc_wrapper.xsa") as xsa:
        for name in ("sha_soc_wrapper.bit", "sha_soc_wrapper.mmi"):
            require(xsa.read(name) == (RELEASE / name).read_bytes(), "XSA differs: " + name)
    elf = (RELEASE / "sha_jtag_test.elf").read_bytes()
    require(elf[:6] == b"\x7fELF\x01\x01" and int.from_bytes(elf[18:20], "little") == 189,
            "ELF must be 32-bit little-endian MicroBlaze")
    print("PASS: four release checksums, XSA matches BIT/MMI, MicroBlaze ELF")
    return elf


def check_vectors(elf):
    vectors = json.loads((ROOT / "data/vectors.json").read_text())
    hashes = []
    blocks = 0
    for index, v in enumerate(vectors, 1):
        data = bytes.fromhex(v["data"])
        digest = hashlib.sha256(data).digest()
        require(digest.hex() == v["sha"], f"vector {index}: reference digest")
        little = b"".join(digest[i:i+4][::-1] for i in range(0, 32, 4))
        require(little in elf, f"vector {index}: digest absent in ELF")
        blocks += (len(data) + 72) // 64
        hashes.append(digest.hex())
    require((len(hashes), blocks) == (27, 161), "vector or block count")
    print("PASS: 27 SHA-256 references in ELF, 161 padded blocks")
    return hashes


def check_log(path, hashes):
    text = path.read_text(encoding="utf-8", errors="replace")
    got = re.findall(r"^\s*SHA256=([a-fA-F0-9]{64})[ \t]*$", text, re.M)
    require(len(got) == len(hashes), f"expected one run, found {len(got)} digests")
    for i, (value, expected) in enumerate(zip(got, hashes), 1):
        require(value.lower() == expected, f"case {i}: digest mismatch")
    require("Blocks completed=161 | failed=0 | skipped=0" in text and
            "Result: PASS (27/27 passed)" in text and "FAIL" not in text, "run summary")
    print("PASS: log matches all 27 vectors in order")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--log", type=Path, help="One UART run of sw/main.c")
    args = parser.parse_args()
    check_design()
    expected = check_vectors(check_release())
    if args.log:
        check_log(args.log, expected)
