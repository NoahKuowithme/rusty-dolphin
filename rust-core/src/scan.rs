use std::path::{Path, PathBuf};
use std::sync::{Mutex, mpsc};
use std::{fs, io, thread};

// The last sender drops when no directory is queued or being scanned.
struct Directory(PathBuf, mpsc::Sender<Directory>);

/// Emits entries concurrently, excluding the root. Counts unreadable entries and directories.
pub fn walk(
    root: &Path,
    cancelled: &(dyn Fn() -> bool + Sync),
    emit: &(dyn Fn(&Path) + Sync),
) -> io::Result<usize> {
    if cancelled() {
        return Err(io::ErrorKind::Interrupted.into());
    }
    let (tx, rx) = mpsc::channel();
    tx.send(Directory(root.to_owned(), tx.clone())).unwrap();
    drop(tx);
    let queue = Mutex::new(rx);
    let worker = || {
        let mut errors = 0usize;
        loop {
            let next = queue.lock().unwrap().recv();
            let Ok(Directory(dir, tx)) = next else { break };
            if cancelled() {
                return Err(io::Error::from(io::ErrorKind::Interrupted));
            }
            let Ok(entries) = fs::read_dir(dir) else {
                errors += 1;
                continue;
            };
            for entry in entries {
                if cancelled() {
                    return Err(io::ErrorKind::Interrupted.into());
                }
                let Ok(entry) = entry else {
                    errors += 1;
                    continue;
                };
                let path = entry.path();
                emit(&path);
                match entry.file_type() {
                    Ok(kind) if kind.is_dir() => tx.send(Directory(path, tx.clone())).unwrap(),
                    Err(_) => errors += 1,
                    _ => {}
                }
            }
        }
        Ok(errors)
    };
    let count = thread::available_parallelism()
        .map_or(1, usize::from)
        .min(8);
    let errors = thread::scope(|scope| {
        let threads: Vec<_> = (0..count).map(|_| scope.spawn(worker)).collect();
        threads
            .into_iter()
            .map(|t| t.join().unwrap())
            .sum::<io::Result<usize>>()
    })?;
    if cancelled() {
        return Err(io::ErrorKind::Interrupted.into());
    }
    Ok(errors)
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::os::unix::fs::symlink;
    use std::sync::atomic::{AtomicBool, Ordering};

    #[test]
    fn visits_entries_once_without_following_links() {
        let root = Path::new(env!("CARGO_MANIFEST_DIR"))
            .join("target")
            .join(format!("scan-{}", std::process::id()));
        fs::create_dir_all(&root).unwrap();
        let dir = root.join("測試");
        fs::create_dir(&dir).unwrap();
        fs::create_dir(root.join("empty")).unwrap();
        fs::write(dir.join(".hidden"), b"hello").unwrap();
        symlink("測試", root.join("alias")).unwrap();
        symlink("missing", root.join("dangling")).unwrap();

        let entries = Mutex::new(Vec::new());
        let errors = walk(&root, &|| false, &|path| {
            entries
                .lock()
                .unwrap()
                .push(path.strip_prefix(&root).unwrap().to_owned());
        })
        .unwrap();
        assert_eq!(errors, 0);
        let mut entries = entries.into_inner().unwrap();
        entries.sort();
        assert_eq!(
            entries,
            ["alias", "dangling", "empty", "測試", "測試/.hidden"].map(PathBuf::from)
        );
        assert_eq!(
            walk(&root.join("missing"), &|| false, &|_| unreachable!()).unwrap(),
            1
        );

        let stop = AtomicBool::new(false);
        let err = walk(&root, &|| stop.load(Ordering::Relaxed), &|_| {
            stop.store(true, Ordering::Relaxed);
        })
        .unwrap_err();
        assert_eq!(err.kind(), io::ErrorKind::Interrupted);
    }
}
