#[test]
fn compare_streams() {
    let data = vec![1u8; 131073];
    let mut other = data.clone();
    assert!(same(&mut &data[..], &mut &other[..], &|| false).unwrap());
    other[131072] = 2;
    assert!(!same(&mut &data[..], &mut &other[..], &|| false).unwrap());
    assert!(!same(&mut &data[..], &mut &data[1..], &|| false).unwrap());
    assert_eq!(
        same(&mut &data[..], &mut &other[..], &|| true)
            .unwrap_err()
            .kind(),
        std::io::ErrorKind::Interrupted
    );
}
use std::{
    ffi::{CStr, OsStr, c_char},
    fs::File,
    io::{self, BufRead, BufReader},
    os::unix::ffi::OsStrExt,
    panic::catch_unwind,
    path::Path,
};
fn same(a: &mut impl BufRead, b: &mut impl BufRead, stop: &dyn Fn() -> bool) -> io::Result<bool> {
    loop {
        if stop() {
            return Err(io::ErrorKind::Interrupted.into());
        }
        let x = a.fill_buf()?;
        let y = b.fill_buf()?;
        let n = x.len().min(y.len());
        if n == 0 {
            return Ok(x.len() == y.len());
        }
        if x[..n] != y[..n] {
            return Ok(false);
        }
        a.consume(n);
        b.consume(n);
    }
}
type Stop = extern "C" fn(usize) -> bool;
// All C strings and callback contexts are borrowed until the synchronous call returns.
unsafe fn path<'a>(p: *const c_char) -> &'a Path {
    Path::new(OsStr::from_bytes(unsafe { CStr::from_ptr(p) }.to_bytes()))
}
#[unsafe(no_mangle)]
unsafe extern "C" fn rf_equal(a: *const c_char, b: *const c_char, stop: Stop, ctx: usize) -> i32 {
    catch_unwind(|| -> io::Result<i32> {
        let open = |p| File::open(unsafe { path(p) }).map(|f| BufReader::with_capacity(131072, f));
        Ok(same(&mut open(a)?, &mut open(b)?, &|| stop(ctx))? as i32)
    })
    .ok()
    .and_then(Result::ok)
    .unwrap_or(-1)
}
mod duplicates;
mod scan;
#[unsafe(no_mangle)]
unsafe extern "C" fn rf_groups(
    paths: *const *const c_char,
    n: usize,
    out: *mut i64,
    stop: Stop,
    ctx: usize,
) -> bool {
    catch_unwind(|| {
        let paths: Vec<_> = unsafe { std::slice::from_raw_parts(paths, n) }
            .iter()
            .map(|&p| unsafe { path(p) })
            .collect();
        let Ok(groups) = duplicates::groups(&paths, &|| stop(ctx)) else {
            return false;
        };
        unsafe { std::slice::from_raw_parts_mut(out, n) }.copy_from_slice(&groups);
        true
    })
    .unwrap_or(false)
}
#[unsafe(no_mangle)]
unsafe extern "C" fn rf_walk(
    root: *const c_char,
    stop: Stop,
    ctx: usize,
    emit: extern "C" fn(usize, *const u8, usize, u8, u64),
    user: usize,
) -> isize {
    catch_unwind(|| {
        let lock = std::sync::Mutex::new(());
        scan::walk(unsafe { path(root) }, &|| stop(ctx), &|p| {
            let bytes = p.as_os_str().as_bytes();
            let meta = p.symlink_metadata();
            let link = meta.as_ref().is_ok_and(|m| m.is_symlink());
            let meta = if link { p.metadata() } else { meta };
            let mut flags = if link { 1 } else { 0 };
            let mut size = 0;
            match meta {
                Ok(m) if m.is_dir() => flags |= 2,
                Ok(m) if m.is_file() => size = m.len(),
                Err(_) if !link => flags |= 4,
                _ => {}
            }
            let _guard = lock.lock().unwrap();
            emit(user, bytes.as_ptr(), bytes.len(), flags, size)
        })
        .map_or(-1, |n| n as isize)
    })
    .unwrap_or(-1)
}
type Index = std::collections::HashMap<[u16; 2], Vec<i32>>;
#[unsafe(no_mangle)]
extern "C" fn rf_index() -> *mut Index {
    Box::into_raw(Box::default())
}
#[unsafe(no_mangle)]
unsafe extern "C" fn rf_free(idx: *mut Index) {
    drop(unsafe { Box::from_raw(idx) })
}
#[unsafe(no_mangle)]
unsafe extern "C" fn rf_add(idx: *mut Index, s: *const u16, n: usize, row: i32) -> bool {
    catch_unwind(|| {
        let idx = unsafe { &mut *idx };
        for w in unsafe { std::slice::from_raw_parts(s, n) }.windows(2) {
            let hits = idx.entry([w[0], w[1]]).or_default();
            if hits.last() != Some(&row) {
                hits.push(row)
            }
        }
    })
    .is_ok()
}
#[unsafe(no_mangle)]
unsafe extern "C" fn rf_candidates(
    idx: *const Index,
    s: *const u16,
    n: usize,
    len: *mut usize,
) -> *const i32 {
    let idx = unsafe { &*idx };
    let hits = unsafe { std::slice::from_raw_parts(s, n) }
        .windows(2)
        .map(|w| idx.get(&[w[0], w[1]]).map_or(&[][..], Vec::as_slice))
        .min_by_key(|a| a.len())
        .unwrap_or_default();
    unsafe { *len = hits.len() };
    hits.as_ptr()
}
mod artwork;
#[unsafe(no_mangle)]
unsafe extern "C" fn rf_cover(
    p: *const c_char,
    edge: u32,
    emit: extern "C" fn(usize, *const u8, usize),
    ctx: usize,
) -> bool {
    catch_unwind(|| {
        let bytes = artwork::cover(unsafe { path(p) })?;
        let png = artwork::thumbnail(&bytes, edge)?;
        emit(ctx, png.as_ptr(), png.len());
        Some(())
    })
    .ok()
    .flatten()
    .is_some()
}
