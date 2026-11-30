import hashlib
import json
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from build_image import download
from offline_inputs import mirror_path


class OfflineInputs(unittest.TestCase):
    def test_required_cached_bytes_and_no_network_fallback(self):
        url = "https://example.invalid/test.apk"
        with tempfile.TemporaryDirectory() as directory, patch.dict(os.environ, PW3_OFFLINE_INPUTS=directory):
            root = Path(directory)
            cached = mirror_path(root, url)
            cached.parent.mkdir()
            cached.write_bytes(b"fixture")
            digest = hashlib.sha256(b"fixture").hexdigest()
            (root/"inputs.json").write_text(json.dumps({url:digest}))
            with patch("urllib.request.urlopen", side_effect=AssertionError("network accessed")):
                self.assertEqual(download(url, root/"unused", digest), cached)
                cached.write_bytes(b"changed")
                with self.assertRaises(ValueError):
                    download(url, root/"unused")
                cached.unlink()
                with self.assertRaises(FileNotFoundError):
                    download(url, root/"unused")
