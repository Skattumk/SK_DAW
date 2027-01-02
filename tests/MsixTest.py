# SPDX-License-Identifier: AGPL-3.0-only
"""Check the Store manifest alone or inside the Windows CI package."""
import sys
import xml.etree.ElementTree as ET
from pathlib import Path
from zipfile import ZipFile


def check_manifest(data):
    root = ET.fromstring(data)
    identity = root.find('{*}Identity')
    assert identity.get('Name') == 'SKproducts.SKDAW'
    assert identity.get('Publisher') == 'CN=C45A3CF5-A790-4E7C-82E4-B518E9CEAF46'
    assert identity.get('ProcessorArchitecture') == 'x64'
    assert int(identity.get('Version').split('.')[0]) > 0
    assert identity.get('Version').endswith('.0')
    assert root.findtext('{*}Properties/{*}PublisherDisplayName') == 'SK products'
    app = root.find('{*}Applications/{*}Application')
    assert app.get('Executable') == 'SK_DAW.exe'
    assert app.get('EntryPoint') == 'Windows.FullTrustApplication'
    assert {c.get('Name') for c in root.find('{*}Capabilities')} == {'runFullTrust', 'microphone'}
    visual = app.find('{*}VisualElements')
    return [root.findtext('{*}Properties/{*}Logo'), visual.get('Square44x44Logo'),
            visual.get('Square150x150Logo')]


if len(sys.argv) == 1:
    check_manifest(Path('packaging/AppxManifest.xml').read_bytes())
else:
    with ZipFile(sys.argv[1]) as package:
        logos = check_manifest(package.read('AppxManifest.xml'))
        assert package.read('SK_DAW.exe') == Path(sys.argv[2]).read_bytes()
        for name, size in zip(logos, (50, 44, 150)):
            image = package.read(name.replace('\\', '/'))
            assert image.startswith(b'\x89PNG\r\n\x1a\n')
            assert image[16:24] == size.to_bytes(4, 'big') * 2
