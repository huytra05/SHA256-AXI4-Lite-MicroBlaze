"""Link one MicroBlaze application against an exported standalone Vitis domain."""
import argparse
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bsp", type=Path, help="Directory with Xilinx.spec, include/ and lib/")
    parser.add_argument("--bench", action="store_true", help="Build the benchmark instead of 27 tests")
    parser.add_argument("--cc", default="mb-gcc", help="MicroBlaze compiler executable")
    args = parser.parse_args()
    bsp = args.bsp.resolve()
    for item in ("Xilinx.spec", "include/xparameters.h", "lib/libxil.a",
                 "lib/libxilstandalone.a", "lib/libxiltimer.a"):
        if not (bsp / item).is_file():
            parser.error(f"Missing {bsp / item}. Build the standalone platform first.")
    out = ROOT / "build" / "sw"
    out.mkdir(parents=True, exist_ok=True)
    elf = out / ("sha_bench.elf" if args.bench else "sha_jtag_test.elf")
    src = ROOT / "sw" / ("sha_bench.c" if args.bench else "main.c")
    cmd = [args.cc, "-mlittle-endian", "-mxl-soft-mul", "-mcpu=v11.0", "-DSDT",
           "-specs=" + (bsp / "Xilinx.spec").as_posix(), "-I" + str(bsp / "include"),
           "-Wall", "-Wextra", "-O2" if args.bench else "-O0", "-g3", "-U__clang__",
           "-Wl,--no-relax", "-Wl,--gc-sections", "-T", str(ROOT / "vitis/lscript.ld"),
           str(src), "-L" + str(bsp / "lib"), "-Wl,--start-group", "-lxilstandalone",
           "-lxiltimer", "-lgloss", "-lxil", "-lgcc", "-lc", "-Wl,--end-group",
           "-o", str(elf)]
    subprocess.run(cmd, check=True)
    print(elf)


if __name__ == "__main__":
    main()
