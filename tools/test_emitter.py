"""Compare the vendored JIT encoder against Espressif's real Xtensa assembler."""
import pathlib
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[1]
SOURCE = ROOT / "upstream/xtensa-jit/components/xjit"

def run(*args):
    subprocess.run([str(a) for a in args], check=True)

with tempfile.TemporaryDirectory(prefix="micro-retro-emit-") as directory:
    temp = pathlib.Path(directory)
    executable = temp / "emit_test"
    run("gcc", "-O1", "-Wall", "-Wno-unused-function", "-I" + str(SOURCE / "include"),
        SOURCE / "test/emit_test.c", "-o", executable)
    for seed in (1, 42, 2026):
        run(executable, temp / "test.S", temp / "expected.bin", temp / "test.map", seed)
        run("xtensa-esp32s3-elf-as", temp / "test.S", "-o", temp / "test.o")
        run("xtensa-esp32s3-elf-objcopy", "-O", "binary", "-j", ".text",
            temp / "test.o", temp / "actual.bin")
        expected = (temp / "expected.bin").read_bytes()
        actual = (temp / "actual.bin").read_bytes()
        if expected != actual:
            raise SystemExit(f"FAIL seed={seed}: encoded bytes differ")
        print(f"PASS seed={seed}: {len(actual)} bytes equal assembler output")
