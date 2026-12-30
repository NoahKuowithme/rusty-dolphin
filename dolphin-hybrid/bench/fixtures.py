# SPDX-License-Identifier: GPL-2.0-or-later
from pathlib import Path
import random

base = Path(__file__).resolve().parent / 'work'
for count in (10_000, 100_000):
    folder = base / str(count)
    folder.mkdir(parents=True, exist_ok=True)
    indices = list(range(count))
    random.Random(260801).shuffle(indices)
    for i in indices:
        name = f'{chr(97 + i % 26)}{i:06}.txt'
        data = name.encode().ljust(63, b' ') + b'\n'
        path = folder / name
        if path.is_symlink():
            raise RuntimeError(name)
        if not path.exists():
            with path.open('xb') as f:
                f.write(data)
        if path.read_bytes() != data:
            raise RuntimeError(name)
    if sum(1 for _ in folder.iterdir()) != count:
        raise RuntimeError('Unexpected fixture contents')
    print(count, count * 64, flush=True)
