// SPDX-License-Identifier: GPL-2.0-or-later
#[test]
fn prefix_wraps_and_checks_entire_name() {
    let keys = [65, 66, 66, 65, 65];
    let idx = unsafe { dolphin_index(keys.as_ptr(), keys.len()) };
    extern "C" fn matches(_: *const std::ffi::c_void, i: i32) -> bool {
        i != 3
    }
    unsafe {
        assert_eq!(dolphin_find(idx, 65, 1, std::ptr::null(), matches), 4);
        assert_eq!(dolphin_find(idx, 66, 4, std::ptr::null(), matches), 1);
        assert_eq!(dolphin_find(idx, 67, 0, std::ptr::null(), matches), -1);
        dolphin_free_index(idx);
    }
}
use std::{collections::HashMap, ffi::c_void};
type Index = HashMap<u16, Vec<i32>>;
// Qt supplies normalized initials in display order. The model owns the returned index.
#[unsafe(no_mangle)]
unsafe extern "C" fn dolphin_index(keys: *const u16, n: usize) -> *mut Index {
    let mut result = Index::new();
    for (i, &key) in unsafe { std::slice::from_raw_parts(keys, n) }
        .iter()
        .enumerate()
    {
        result.entry(key).or_default().push(i as i32);
    }
    Box::into_raw(Box::new(result))
}
#[unsafe(no_mangle)]
unsafe extern "C" fn dolphin_free_index(idx: *mut Index) {
    drop(unsafe { Box::from_raw(idx) })
}
#[unsafe(no_mangle)]
unsafe extern "C" fn dolphin_find(
    idx: *const Index,
    key: u16,
    start: i32,
    ctx: *const c_void,
    check: extern "C" fn(*const c_void, i32) -> bool,
) -> i32 {
    let Some(rows) = unsafe { &*idx }.get(&key) else {
        return -1;
    };
    let (before, after) = rows.split_at(rows.partition_point(|&row| row < start));
    after
        .iter()
        .chain(before)
        .copied()
        .find(|&row| check(ctx, row))
        .unwrap_or(-1)
}
