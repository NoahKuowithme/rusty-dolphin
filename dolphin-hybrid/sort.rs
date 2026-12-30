// SPDX-License-Identifier: GPL-2.0-or-later

#[cfg(test)]
mod tests {
    use super::*;
    use std::ptr::{null, null_mut};

    extern "C" fn less(ctx: *const c_void, a: *const c_void, b: *const c_void) -> bool {
        unsafe {
            let (a, b) = (*a.cast::<usize>(), *b.cast::<usize>());
            if *ctx.cast::<bool>() { a > b } else { a < b }
        }
    }

    #[test]
    fn preserves_equal_keys_across_merges() {
        for n in [0, 1, 2, 3, 99, 100, 101, 1024, 10003] {
            let keys: Vec<usize> = (0..n).map(|i| (i * 53 + 19) % 31).collect();
            for desc in [false, true] {
                let mut actual: Vec<_> = keys
                    .iter()
                    .map(|v| std::ptr::from_ref(v).cast::<c_void>())
                    .collect();
                let mut expected = actual.clone();
                expected.sort_by_key(|p| {
                    let key = unsafe { *p.cast::<usize>() };
                    if desc { usize::MAX - key } else { key }
                });
                assert!(unsafe {
                    dolphin_stable_sort(
                        actual.as_mut_ptr().cast(),
                        n,
                        std::ptr::from_ref(&desc).cast(),
                        less,
                    )
                });
                assert_eq!(actual, expected);
            }
        }
    }

    #[test]
    fn empty_range_never_calls_comparator() {
        assert!(unsafe { dolphin_stable_sort(null_mut(), 0, null(), less) });
    }
}

use std::ffi::c_void;
type Item = *const c_void;
type Less = extern "C" fn(*const c_void, Item, Item) -> bool;

/// # Safety
/// `items` is an exclusive, contiguous array of n live Qt item pointers.
/// The synchronous callback must not throw, mutate the array or outlive ctx.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn dolphin_stable_sort(
    items: *mut c_void,
    n: usize,
    ctx: *const c_void,
    less: Less,
) -> bool {
    if n < 2 {
        return true;
    }
    let mut scratch = Vec::new();
    if scratch.try_reserve_exact(n / 2).is_err() {
        return false;
    }
    let items = unsafe { std::slice::from_raw_parts_mut(items.cast::<Item>(), n) };
    merge_sort(items, &mut scratch, &|a, b| less(ctx, a, b));
    true
}

// Copy only the left run; the right run stays ahead of the write cursor.
fn merge_sort(items: &mut [Item], scratch: &mut Vec<Item>, less: &impl Fn(Item, Item) -> bool) {
    if items.len() < 2 {
        return;
    }
    let mid = items.len() / 2;
    merge_sort(&mut items[..mid], scratch, less);
    merge_sort(&mut items[mid..], scratch, less);
    if !less(items[mid], items[mid - 1]) {
        return;
    }
    scratch.clear();
    scratch.extend_from_slice(&items[..mid]);
    let (mut left, mut right, mut out) = (0, mid, 0);
    while left < mid && right < items.len() {
        if less(items[right], scratch[left]) {
            items[out] = items[right];
            right += 1;
        } else {
            items[out] = scratch[left];
            left += 1;
        }
        out += 1;
    }
    if left < mid {
        items[out..].copy_from_slice(&scratch[left..]);
    }
}
