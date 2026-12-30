# SPDX-License-Identifier: GPL-2.0-or-later
from pathlib import Path
from statistics import median
import json, sys

rows = [json.loads(line) for line in Path(sys.argv[1]).read_text().splitlines()]
metrics = {
    'load_ms':'初次載入並排好檔名',
    'sort_ms':'切換為降序',
    'first_ms':'首次鍵盤跳檔',
    'repeat100_ms':'後續跳檔 100 次（合計）',
    'filter_ms':'套用篩選 42',
    'restore_ms':'清除篩選',
    'walk_ms':'計數與容量',
    'peak_kib':'模型測試峰值 RSS（MiB）'
}
assert len(rows) == 28
print('# Dolphin 26.08.1 原生模型效能比較\n')
print('單位為毫秒，記憶體除外。列出 6 次中位數與［最小值，最大值］。變化率按混合版 / 原版 − 1 計算，負值表示耗時或用量降低。最後一欄是混合版數值較低的配對次數。')
for count in (10000, 100000):
    print(f'\n## {count:,} 筆\n')
    batch = [row for row in rows if row['count'] == count]
    assert len({tuple(r[k] for k in ('order_ok','filtered','first_row','row_sum','walk_count','walk_bytes')) for r in batch}) == 1
    print(f"符合篩選 {batch[0]['filtered']:,} 筆，容量 {batch[0]['walk_bytes']:,} bytes。\n")
    print('| 操作 | 原版 | Rust 混合版 | 變化 | 較低次數 |\n|---|---:|---:|---:|---:|')
    for k,label in metrics.items():
        def samples(v):
            series = [r for r in batch if r['version'] == v]
            assert [r['pair'] for r in series] == list(range(7))
            return [r[k] / (1024 if k=='peak_kib' else 1) for r in series[1:]]
        a,b = samples('original'), samples('hybrid')
        def show(s):
            return f'{median(s):,.2f} ［{min(s):,.2f}，{max(s):,.2f}］'
        diff = 100*(median(b)/median(a)-1)
        print(f'| {label} | {show(a)} | {show(b)} | {diff:+.1f}% | {sum(y<x for x,y in zip(a,b))}/6 |')
