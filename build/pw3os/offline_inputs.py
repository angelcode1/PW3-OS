"""Local mirror for the pinned image inputs. Empty caches never fall back online."""
import hashlib
import json
import os
from pathlib import Path
from urllib.parse import urlsplit


def mirror_path(root, url):
    parts = urlsplit(url)
    if parts.scheme != "https" or not parts.netloc or ".." in Path(parts.path).parts:
        raise ValueError("Invalid image input URL")
    return root / parts.netloc / parts.path.lstrip("/")


def local_input(url):
    directory = os.environ.get("PW3_OFFLINE_INPUTS")
    if not directory:
        return None
    root = Path(directory)
    path = mirror_path(root, url)
    if not path.is_file():
        raise FileNotFoundError(f"Missing offline image input: {path}")
    with (root / "inputs.json").open() as f:
        expected = json.load(f).get(url)
    with path.open("rb") as f:
        actual = hashlib.file_digest(f, "sha256").hexdigest()
    if expected != actual:
        raise ValueError(f"Offline input checksum mismatch: {path.name}")
    return path
