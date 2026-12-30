// SPDX-License-Identifier: GPL-2.0-or-later

use core::ffi::c_void;

// These values are produced by the C++ FTS adapter.
#[repr(u8)]
#[derive(Clone, Copy)]
#[allow(dead_code)]
pub enum Kind {
    End,
    Cancelled,
    Ignore,
    Error,
    Dir,
    Item,
}

#[repr(C)]
#[derive(Default)]
pub struct Entry {
    name: *const u8,
    len: usize,
    level: i32,
    bytes: i64,
    elapsed: i64,
}

#[repr(C)]
pub struct Totals {
    size: i64,
    count: i32,
    cancelled: bool,
}

/// # Safety
/// The callbacks borrow ctx synchronously. For Dir and Item, next supplies
/// a readable name of len bytes until the next callback.
#[unsafe(no_mangle)]
pub unsafe extern "C" fn dolphin_walk(
    ctx: *mut c_void,
    hidden: bool,
    depth: i32,
    next: unsafe extern "C" fn(*mut c_void, bool, *mut Entry) -> Kind,
    progress: unsafe extern "C" fn(*mut c_void, i32, i64),
) -> Totals {
    let mut totals = Totals {
        size: -1,
        count: -1,
        cancelled: false,
    };
    let mut entry = Entry::default();
    let mut skip = false;
    loop {
        let kind = unsafe { next(ctx, skip, &mut entry) };
        skip = false;
        let directory = match kind {
            Kind::End => break,
            Kind::Cancelled => {
                totals.cancelled = true;
                break;
            }
            Kind::Ignore => continue,
            Kind::Error => {
                skip = true;
                continue;
            }
            Kind::Dir => true,
            Kind::Item => false,
        };
        if !hidden {
            let name = unsafe { core::slice::from_raw_parts(entry.name, entry.len) };
            // Dolphin exempts the whole .git prefix, including .gitignore.
            if name.starts_with(b".") && !name.starts_with(b".git") {
                skip = directory;
                continue;
            }
        }
        if directory {
            if entry.level == 0 {
                totals.count = 0;
                totals.size = 0;
            }
            if entry.level > depth {
                skip = true;
                continue;
            }
        } else {
            totals.size = totals.size.saturating_add(entry.bytes);
        }
        if entry.level == 1 {
            totals.count = totals.count.saturating_add(1);
        }
        if entry.level == 0 || entry.elapsed > 200 {
            unsafe { progress(ctx, totals.count, totals.size) }
        }
    }
    totals
}

#[cfg(test)]
mod tests {
    use super::*;

    #[derive(Default)]
    struct Script {
        events: Vec<(Kind, i32, &'static str, i64, i64)>,
        skipped: Vec<usize>,
        progress: Vec<(i32, i64)>,
        cursor: usize,
    }

    unsafe extern "C" fn next(ctx: *mut c_void, skip: bool, entry: *mut Entry) -> Kind {
        let s = unsafe { &mut *ctx.cast::<Script>() };
        if skip {
            s.skipped.push(s.cursor - 1);
        }
        let Some(&(kind, level, name, bytes, elapsed)) = s.events.get(s.cursor) else {
            return Kind::End;
        };
        s.cursor += 1;
        unsafe {
            *entry = Entry {
                name: name.as_ptr(),
                len: name.len(),
                level,
                bytes,
                elapsed,
            };
        }
        kind
    }

    unsafe extern "C" fn progress(ctx: *mut c_void, count: i32, size: i64) {
        unsafe { &mut *ctx.cast::<Script>() }
            .progress
            .push((count, size));
    }

    fn run(s: &mut Script, hidden: bool, depth: i32) -> Totals {
        unsafe { dolphin_walk((s as *mut Script).cast(), hidden, depth, next, progress) }
    }

    #[test]
    fn count_first_level_and_prune() {
        let mut s = Script {
            events: vec![
                (Kind::Dir, 0, "root", 0, 0),
                (Kind::Dir, 1, ".cache", 0, 1),
                (Kind::Dir, 1, ".git", 0, 2),
                (Kind::Item, 2, "nested", 10, 200),
                (Kind::Dir, 2, "deep", 0, 200),
                (Kind::Item, 1, ".gitignore", 5, 201),
                (Kind::Item, 1, ".other", 2, 1),
                (Kind::Item, 1, "link", 0, 1),
                (Kind::Ignore, 1, "postorder", 0, 1),
                (Kind::Error, 1, "error", 0, 1),
            ],
            ..Default::default()
        };
        let result = run(&mut s, false, 1);
        assert_eq!((result.count, result.size), (3, 15));
        assert_eq!(s.skipped, [1, 4, 9]);
        assert_eq!(s.progress, [(0, 0), (2, 15)]);
    }

    #[test]
    fn depth_zero_and_hidden() {
        let mut s = Script {
            events: vec![
                (Kind::Dir, 0, ".root", 0, 0),
                (Kind::Dir, 1, "child", 0, 1),
                (Kind::Item, 1, ".file", 42, 2),
            ],
            ..Default::default()
        };
        let result = run(&mut s, true, 0);
        assert_eq!((result.count, result.size), (1, 42));
        assert_eq!(s.skipped, [1]);
    }

    #[test]
    fn cancellation_stops_reading() {
        let mut s = Script {
            events: vec![
                (Kind::Dir, 0, "root", 0, 0),
                (Kind::Cancelled, 1, "", 0, 0),
                (Kind::Item, 1, "later", 1, 20),
            ],
            ..Default::default()
        };
        assert!(run(&mut s, true, 1).cancelled);
        assert_eq!(s.cursor, 2);
    }
}
