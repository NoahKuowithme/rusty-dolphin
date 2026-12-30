# SPDX-License-Identifier: GPL-2.0-or-later
import json
from pathlib import Path
import subprocess

root = Path(__file__).resolve().parent
versions = ('original', 'hybrid')
with (root / 'work/samples.jsonl').open('x') as out:
    for n in (10000, 100000):
        for pair in range(7):
            for version in (versions if pair % 2 else versions[::-1]):
                data = subprocess.check_output(['bash', root / 'one.sh', version, str(n)], text=True)
                walk, model = map(json.loads, data.splitlines())
                if not (walk['walk_count'] == model['count'] == n and walk['walk_bytes'] == n * 64
                        and model['order_ok'] and model['first_row'] == n // 2
                        and model['filtered'] == sum('42' in f'{i:06}' for i in range(n))
                        and model['row_sum'] == sum(i * (n - 1) // 99 for i in range(100))):
                    raise RuntimeError(data)
                row = dict(pair=pair, version=version, **walk, **model)
                print(json.dumps(row), file=out, flush=True)
                print(n, pair, version, round(model['load_ms']), round(model['repeat100_ms']), flush=True)
