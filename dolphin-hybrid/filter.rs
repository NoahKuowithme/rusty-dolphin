// SPDX-License-Identifier: GPL-2.0-or-later

/// Match Qt's UTF-16 code units after the caller applies its case policy.
///
/// # Safety
/// Each non-null pointer must identify an aligned, readable array of the
/// indicated number of u16 values, unchanged for the duration of this call.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn dolphin_contains(
    text: *const u16,
    n: usize,
    pattern: *const u16,
    m: usize,
) -> bool {
    if m == 0 {
        return true;
    }
    if m > n || text.is_null() || pattern.is_null() {
        return false;
    }
    let text = unsafe { std::slice::from_raw_parts(text, n) };
    let pattern = unsafe { std::slice::from_raw_parts(pattern, m) };
    if m == 1 {
        return text.contains(&pattern[0]);
    }
    text.windows(m)
        .any(|w| w[0] == pattern[0] && w[m - 1] == pattern[m - 1] && w == pattern)
}

#[cfg(test)]
mod tests {
    use super::dolphin_contains;
    use std::ptr::null;

    fn contains(text: &[u16], pattern: &[u16]) -> bool {
        unsafe { dolphin_contains(text.as_ptr(), text.len(), pattern.as_ptr(), pattern.len()) }
    }

    #[test]
    fn empty_and_null() {
        unsafe {
            assert!(dolphin_contains(null(), 0, null(), 0));
            assert!(!dolphin_contains(null(), 1, [1].as_ptr(), 1));
            assert!(!dolphin_contains([1].as_ptr(), 1, null(), 1));
        }
        assert!(contains(&[0], &[]));
        assert!(!contains(&[], &[0]));
    }

    #[test]
    fn exact_code_units() {
        let text: Vec<_> = "資料📁\0A.txt".encode_utf16().collect();
        for p in ["資料", "料📁", "📁\0A", ".txt", "t"] {
            assert!(contains(&text, &p.encode_utf16().collect::<Vec<_>>()));
        }
        assert!(!contains(&text, &[b'a' as u16]));
        assert!(contains(&text, &text[3..4]));
        assert!(contains(&text, &text));
    }

    #[test]
    fn overlap_and_bounds() {
        assert!(contains(&[1, 1, 1, 2], &[1, 1, 2]));
        assert!(!contains(&[1, 1, 1, 2], &[1, 1, 3]));
        assert!(!contains(&[1, 1], &[1, 1, 2]));
    }
}
