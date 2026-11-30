"""One-time preparation of inputs for a disconnected full Alpine image build."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import tempfile

import build_image as image
from offline_inputs import mirror_path


def prepare(output):
    if os.environ.get("PW3_OFFLINE_INPUTS"):
        raise ValueError("Unset PW3_OFFLINE_INPUTS during online preparation.")
    output.mkdir(exist_ok=True, parents=True)
    manifest = output / "inputs.json"
    if manifest.exists():
        raise FileExistsError(manifest)
    records = {}

    def fetch(url, unused=None, expected=None):
        path = mirror_path(output, url)
        path = download(url, path, expected)
        records[url] = image.sha256(path)
        return path

    download = image.download
    mini = f"{image.ALPINE}/releases/armv7/{image.MINI}"
    mini_sha = fetch(mini+".sha256").read_text().split()[0]
    tasks = [(mini, mini_sha), (f"https://github.com/koreader/koreader/releases/download/"
                              f"{image.KOREADER_VER}/{image.KOREADER_ZIP}", image.KOREADER_SHA)]
    tasks.extend((f"https://ebible.org/Scriptures/{name}", None) for name in image.VPLS.values())
    url = "https://github.com/pragyaangaur/Inkwell.git"
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        ui = work / "Inkwell"
        image.run("git", "clone", "--quiet", "--no-checkout", url, ui)
        image.run("git", "checkout", "-q", "-b", "pw3-input", image.CODEX_UI_UPSTREAM_REF, cwd=ui)
        bundle = mirror_path(output, url)
        bundle.parent.mkdir(parents=True, exist_ok=True)
        image.run("git", "bundle", "create", bundle.resolve(), "refs/heads/pw3-input", cwd=ui)
        records[url] = image.sha256(bundle)
        packages = image.resolve_pkgs(work, ui, fetch=fetch)
        tasks.extend((f"{image.ALPINE}/{p.split('/')[0]}/armv7/{p.split('/')[1]}.apk", None)
                     for p in packages)
        with ThreadPoolExecutor(max_workers=6) as pool:
            list(pool.map(lambda item: fetch(item[0], expected=item[1]), tasks))
    manifest.write_text(json.dumps(records, indent=2, sort_keys=True)+"\n")
    print(f"Recorded {len(records)} image inputs.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    prepare(parser.parse_args().output.resolve())
