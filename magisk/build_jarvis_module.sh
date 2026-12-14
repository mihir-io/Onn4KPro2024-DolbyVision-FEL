#!/usr/bin/env bash
set -euo pipefail
repo=$(cd "$(dirname "$0")/.." && pwd)
variant=$repo/magisk/onn_dvfel_jarvis
for script in customize.sh service.sh; do
    sh -n "$variant/$script"
done

python3 -I - "$repo" <<'PY'
from pathlib import Path
import sys
from zipfile import ZipFile, ZIP_DEFLATED

repo = Path(sys.argv[1])
variant = repo / 'magisk/onn_dvfel_jarvis'
output = repo / 'dist/onn-dvfel-jarvis-16202347-magisk.zip'
with ZipFile(output, 'w', ZIP_DEFLATED) as archive:
    for name in ('customize.sh', 'module.prop', 'service.sh'):
        archive.writestr(name, (variant / name).read_bytes().replace(b'\r\n', b'\n'))
    metadata = repo / 'magisk/onn_dvfel'
    installer = metadata / 'META-INF/com/google/android'
    for name in ('update-binary', 'updater-script'):
        path = installer / name
        archive.writestr(path.relative_to(metadata).as_posix(),
                         path.read_bytes().replace(b'\r\n', b'\n'))
    archive.write(repo / 'dist/dvfel-jarvis-16202347.ko', 'dvfel.ko')
with ZipFile(output) as archive:
    invalid = archive.testzip()
    if invalid is not None:
        raise ValueError(f'Invalid zip member {invalid}')
print(output)
PY
