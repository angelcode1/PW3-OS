"""Build every PW3 game offline from repository inputs with Zig 0.14.1."""
import argparse
import gzip
import shutil
from pathlib import Path
import tempfile

from codex_sleep import patch_codex_sleep

HERE = Path(__file__).resolve().parent
GAME_SOURCES = {
    "pw3-games": "games-menu.c", "pw3-puzzles": "puzzles.c",
    "pw3-pocket": "games/pocket.c", "pw3-chess": "games/chess.c",
}
GAME_TITLES = ["Memory Match", "Sudoku", "Arithmetic Cages", "Mini Crosswords",
               "Mahjong Solitaire", "Solo Tiles", "Word Tiles", "Chess"]


def dictionary_header(path):
    groups = [[] for _ in range(10)]
    with gzip.open(HERE / "games/enable2k.txt.gz", "rt", encoding="ascii") as words:
        for line in words:
            word = line.strip().upper()
            if word.isalpha() and 2 <= len(word) <= 9:
                groups[len(word)].append(word)
    with path.open("w", encoding="ascii") as header:
        for length in range(2, 10):
            entries = sorted(set(groups[length]))
            groups[length] = entries
            header.write(f"static const char words_{length}[] =\n")
            for start in range(0, len(entries), 48):
                header.write('"' + ''.join(entries[start:start + 48]) + '"\n')
            header.write(";\n")
        pointers = ["0", "0"] + [f"words_{n}" for n in range(2, 10)]
        header.write("static const char *const vocabulary[] = {" + ",".join(pointers) + "};\n")
        counts = [str(len(group)) for group in groups]
        header.write("static const int vocabulary_counts[] = {" + ",".join(counts) + "};\n")


def build_games(repo, output, compiler):
    with tempfile.TemporaryDirectory(prefix="pw3-games-") as tmp:
        headers = Path(tmp) / "ui"
        shutil.copytree(HERE / "games/ui", headers)
        sleep = headers / "sleep.h"
        sleep.write_text(patch_codex_sleep(sleep.read_text()))
        dictionary_header(headers / "dictionary.h")
        includes = ("-I" + str(headers), "-I" + str(repo / "apps/pw3-bible/vendor"), "-g0", "-s")
        for binary, source in GAME_SOURCES.items():
            compiler(HERE / source, output / binary, extra=includes)


if __name__ == "__main__":
    from build_image import crosscompile
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    if any((args.output / name).exists() for name in GAME_SOURCES):
        parser.error("output already contains game binaries")
    build_games(HERE.parents[1], args.output, crosscompile)
