"""Materialize pinned upstream sources plus our overlay in an ignored build tree."""
from pathlib import Path
import shutil
ROOT = Path(__file__).resolve().parents[1]
DEST = ROOT / "build" / "retro-go"
def prepare():
    if DEST.exists():
        raise SystemExit("Build tree already exists; use it or remove build/retro-go explicitly before preparing again.")
    shutil.copytree(ROOT / "upstream/retro-go", DEST, ignore=shutil.ignore_patterns(".git", "build", "sdkconfig.old"))
    shutil.copytree(ROOT / "boards/micro-retro", DEST / "components/retro-go/targets/micro-retro")
    c = DEST / "components/retro-go/config.h"
    c.write_text(c.read_text().replace('#if defined(RG_TARGET_BRUTZELBOY)', '#if defined(RG_TARGET_MICRO_RETRO)\n#include "targets/micro-retro/config.h"\n#elif defined(RG_TARGET_BRUTZELBOY)', 1))
    shutil.copytree(ROOT / "firmware/gbsp", DEST / "gbsp")
    for name in ("xjit", "gbsp-libretro"):
        shutil.copytree(ROOT / "upstream/xtensa-jit/components" / name, DEST / "components" / name)
    apps = DEST / "launcher/main/applications.c"
    text = apps.read_text()
    anchor = '    application("Nintendo Gameboy Color", "gbc", "gbc gb zip", "retro-core", 0);'
    assert anchor in text
    apps.write_text(text.replace(anchor, anchor + '\n    application("Game Boy Advance (experimental)", "gba", "gba", "gbsp", 0);'))
    tool = DEST / "rg_tool.py"
    tool.write_text(tool.read_text().replace("# PROJECT_APPS = {}", "PROJECT_APPS['gbsp'] = [0, 16, 3145728]", 1))
    print(DEST)
if __name__ == "__main__": prepare()
