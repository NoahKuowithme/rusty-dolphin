use sha2::{Digest, Sha256};
use std::collections::{BTreeMap, HashSet};
use std::fs;
use std::io::{self, Read};
use std::os::unix::fs::MetadataExt;
use std::path::Path;

const PREFIX: u64 = 16 * 1024;

fn check_stop(cancelled: &dyn Fn() -> bool) -> io::Result<()> {
    if cancelled() {
        return Err(io::ErrorKind::Interrupted.into());
    }
    Ok(())
}

fn digest(
    path: &Path,
    size: u64,
    limit: u64,
    buffer: &mut [u8],
    cancelled: &dyn Fn() -> bool,
) -> io::Result<[u8; 32]> {
    check_stop(cancelled)?;
    let mut file = fs::File::open(path)?;
    let mut hash = Sha256::new();
    let mut left = size.min(limit);
    while left > 0 {
        check_stop(cancelled)?;
        let n = left.min(buffer.len() as u64) as usize;
        file.read_exact(&mut buffer[..n])?;
        hash.update(&buffer[..n]);
        left -= n as u64;
    }
    if file.metadata()?.len() != size {
        return Err(io::Error::other("file size changed"));
    }
    Ok(hash.finalize().into())
}

pub fn groups(paths: &[&Path], cancelled: &dyn Fn() -> bool) -> io::Result<Vec<i64>> {
    let mut ids = vec![0; paths.len()];
    let mut seen = HashSet::new();
    let mut sizes = BTreeMap::<u64, Vec<usize>>::new();
    for (i, path) in paths.iter().enumerate() {
        check_stop(cancelled)?;
        match fs::symlink_metadata(path) {
            Ok(m) if m.is_file() && seen.insert((m.dev(), m.ino())) => {
                sizes.entry(m.len()).or_default().push(i);
            }
            Ok(_) => {}
            Err(_) => ids[i] = -1,
        }
    }

    let mut buffer = vec![0; 256 * 1024];
    let mut number = 0;
    for (size, candidates) in sizes {
        let mut buckets = vec![candidates];
        for limit in [PREFIX, u64::MAX] {
            let mut next = Vec::new();
            for bucket in buckets {
                if bucket.len() < 2 {
                    continue;
                }
                let mut hashes = BTreeMap::<[u8; 32], Vec<usize>>::new();
                for i in bucket {
                    match digest(paths[i], size, limit, &mut buffer, cancelled) {
                        Ok(key) => hashes.entry(key).or_default().push(i),
                        Err(e) if e.kind() == io::ErrorKind::Interrupted => return Err(e),
                        Err(_) => ids[i] = -1,
                    }
                }
                next.extend(hashes.into_values().filter(|group| group.len() > 1));
            }
            buckets = next;
            if size <= limit || buckets.is_empty() {
                break;
            }
        }
        for group in buckets {
            number += 1;
            for i in group {
                ids[i] = number;
            }
        }
    }
    check_stop(cancelled)?;
    Ok(ids)
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::os::unix::fs::symlink;

    #[test]
    fn staged_groups_and_aliases() {
        let dir = Path::new(env!("CARGO_MANIFEST_DIR"))
            .join("target")
            .join(format!(
                "duplicate-test-{}",
                std::time::SystemTime::now()
                    .duration_since(std::time::UNIX_EPOCH)
                    .unwrap()
                    .as_nanos()
            ));
        fs::create_dir_all(&dir).unwrap();
        let paths = [
            "原件", "copy", "tail", "head", "empty", "empty2", "hard", "sym", "missing",
        ]
        .map(|name| dir.join(name));
        let mut bytes = vec![0u8; 1024 * 1024 + 1];
        fs::write(&paths[0], &bytes).unwrap();
        fs::write(&paths[1], &bytes).unwrap();
        *bytes.last_mut().unwrap() = 1;
        fs::write(&paths[2], &bytes).unwrap();
        bytes[0] = 1;
        fs::write(&paths[3], bytes).unwrap();
        fs::write(&paths[4], []).unwrap();
        fs::write(&paths[5], []).unwrap();
        fs::hard_link(&paths[0], &paths[6]).unwrap();
        symlink(&paths[0], &paths[7]).unwrap();
        let refs = paths.each_ref().map(|p| p.as_path());
        let ids = groups(&refs, &|| false).unwrap();
        assert!(ids[0] > 0 && ids[4] > 0 && ids[0] != ids[4]);
        assert_eq!(ids, [ids[0], ids[0], 0, 0, ids[4], ids[4], 0, 0, -1]);
    }

    #[test]
    fn cancellation_interrupts_before_io() {
        let error = groups(&[Path::new("missing")], &|| true).unwrap_err();
        assert_eq!(error.kind(), io::ErrorKind::Interrupted);
    }
}
