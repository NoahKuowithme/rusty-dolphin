use image::{ImageFormat, ImageReader, Limits};
use std::fs::File;
use std::io::Cursor;
use std::path::Path;
use symphonia::core::{
    io::MediaSourceStream,
    meta::{Limit, MetadataOptions, StandardVisualKey, Visual},
    probe::Hint,
};

const MAX_BYTES: usize = 16 * 1024 * 1024;

fn front_cover<'a>(visuals: impl IntoIterator<Item = &'a Visual>) -> Option<Vec<u8>> {
    visuals
        .into_iter()
        .find(|v| {
            v.usage == Some(StandardVisualKey::FrontCover)
                && !v.data.is_empty()
                && v.data.len() <= MAX_BYTES
        })
        .map(|v| v.data.to_vec())
}

pub fn cover(path: &Path) -> Option<Vec<u8>> {
    let source = MediaSourceStream::new(Box::new(File::open(path).ok()?), Default::default());
    let mut hint = Hint::new();
    if let Some(ext) = path.extension().and_then(|s| s.to_str()) {
        hint.with_extension(ext);
    }
    let options = MetadataOptions {
        limit_metadata_bytes: Limit::Maximum(MAX_BYTES),
        limit_visual_bytes: Limit::Maximum(MAX_BYTES),
    };
    let mut result = symphonia::default::get_probe()
        .format(&hint, source, &Default::default(), &options)
        .ok()?;
    let external = result.metadata.get();
    let internal = result.format.metadata();
    front_cover(
        external
            .iter()
            .flat_map(|m| m.current())
            .chain(internal.current())
            .flat_map(|r| r.visuals()),
    )
}

pub fn thumbnail(bytes: &[u8], edge: u32) -> Option<Vec<u8>> {
    if edge == 0 || bytes.len() > MAX_BYTES {
        return None;
    }
    let mut limits = Limits::default();
    limits.max_image_width = Some(8192);
    limits.max_image_height = Some(8192);
    limits.max_alloc = Some(128 * 1024 * 1024);
    let mut reader = ImageReader::new(Cursor::new(bytes))
        .with_guessed_format()
        .ok()?;
    reader.limits(limits);
    let mut image = reader.decode().ok()?;
    if image.width().max(image.height()) > edge {
        image = image.thumbnail(edge, edge);
    }
    let mut out = Cursor::new(Vec::new());
    image.write_to(&mut out, ImageFormat::Png).ok()?;
    Some(out.into_inner())
}

#[cfg(test)]
mod tests {
    use super::*;
    use image::{DynamicImage, GenericImageView};

    fn picture(width: u32, height: u32, format: ImageFormat) -> Vec<u8> {
        let mut out = Cursor::new(Vec::new());
        DynamicImage::new_rgb8(width, height)
            .write_to(&mut out, format)
            .unwrap();
        out.into_inner()
    }

    #[test]
    fn selects_front_only() {
        let visual = |usage, data: Vec<u8>| Visual {
            usage: Some(usage),
            media_type: "image/png".into(),
            dimensions: None,
            bits_per_pixel: None,
            color_mode: None,
            tags: vec![],
            data: data.into_boxed_slice(),
        };
        let back = visual(
            StandardVisualKey::BackCover,
            picture(4, 4, ImageFormat::Png),
        );
        let front = visual(
            StandardVisualKey::FrontCover,
            picture(6, 6, ImageFormat::Png),
        );
        assert_eq!(front_cover([&back]), None);
        assert_eq!(front_cover([&back, &front]).as_deref(), Some(&*front.data));
    }

    #[test]
    fn png_thumbnail_preserves_aspect_without_upscaling() {
        let bytes = picture(32, 16, ImageFormat::Jpeg);
        for (edge, dims) in [(8, (8, 4)), (64, (32, 16))] {
            let png = thumbnail(&bytes, edge).unwrap();
            assert_eq!(image::guess_format(&png).unwrap(), ImageFormat::Png);
            assert_eq!(image::load_from_memory(&png).unwrap().dimensions(), dims);
        }
    }

    #[test]
    fn rejects_bad_or_oversized_images() {
        assert!(thumbnail(b"invalid", 16).is_none());
        assert!(thumbnail(&picture(8, 8, ImageFormat::Png), 0).is_none());
        assert!(thumbnail(&picture(8193, 1, ImageFormat::Png), 32).is_none());
    }
}
