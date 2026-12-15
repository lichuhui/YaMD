//! Minimal C ABI for resvg 0.51.0 used by YaMD's `service/image_svg.c`.
//!
//! The upstream `resvg-capi` crate exists, but its default features pull in
//! text shaping, system font enumeration and raster image decoding. YaMD's
//! image contract is static SVG built from shapes and paths, so this wrapper
//! keeps the surface to two calls: size probe and RGBA rendering.

use std::panic::{catch_unwind, AssertUnwindSafe};
use std::slice;

use resvg::tiny_skia;
use resvg::usvg;

/// True when the root `<svg>` declares a size: a viewBox, or both width and
/// height. usvg otherwise fills in its 100x100 default, which would make an
/// empty `<svg/>` look like a 100x100 picture; YaMD's image contract is that a
/// size-less SVG is unavailable rather than guessed.
fn has_declared_size(data: &[u8]) -> bool {
    let data = data.strip_prefix(&[0xEF, 0xBB, 0xBF]).unwrap_or(data);
    let Ok(text) = std::str::from_utf8(data) else {
        return false;
    };
    let Ok(document) = roxmltree::Document::parse(text) else {
        return false;
    };
    let root = document.root_element();
    if root.tag_name().name() != "svg" {
        return false;
    }
    root.attribute("viewBox").is_some()
        || (root.attribute("width").is_some() && root.attribute("height").is_some())
}

/// Parses an SVG and writes its width and height.
///
/// Returns 0 on success, 1 when the input is not a valid SVG or has no
/// positive size, 2 on an internal failure.
#[no_mangle]
pub unsafe extern "C" fn yamd_resvg_size(
    data: *const u8,
    len: usize,
    out_w: *mut f32,
    out_h: *mut f32,
) -> i32 {
    if data.is_null() || len == 0 || out_w.is_null() || out_h.is_null() {
        return 1;
    }
    let bytes = slice::from_raw_parts(data, len);
    if !has_declared_size(bytes) {
        return 1;
    }
    let result = catch_unwind(AssertUnwindSafe(|| -> Result<(f32, f32), ()> {
        let tree = usvg::Tree::from_data(
            bytes,
            &usvg::Options::default(),
            &usvg::Resolvers::default(),
        )
        .map_err(|_| ())?;
        let size = tree.size();
        let w = size.width();
        let h = size.height();
        if !(w.is_finite() && h.is_finite() && w > 0.0 && h > 0.0) {
            return Err(());
        }
        Ok((w, h))
    }));
    match result {
        Ok(Ok((w, h))) => {
            *out_w = w;
            *out_h = h;
            0
        }
        Ok(Err(())) => 1,
        Err(_) => 2,
    }
}

/// Parses and rasterizes an SVG into straight (non-premultiplied) RGBA8888.
///
/// `out` must hold `width * height * 4` bytes. The dimensions are supplied by
/// the caller after rounding `yamd_resvg_size`'s answer, matching what the
/// previous SVG backend did.
///
/// Returns 0 on success, 1 on bad input/argument, 2 on an internal failure.
#[no_mangle]
pub unsafe extern "C" fn yamd_resvg_render(
    data: *const u8,
    len: usize,
    width: u32,
    height: u32,
    out: *mut u8,
) -> i32 {
    if data.is_null() || len == 0 || out.is_null() || width == 0 || height == 0 {
        return 1;
    }
    let bytes = slice::from_raw_parts(data, len);
    if !has_declared_size(bytes) {
        return 1;
    }
    let result = catch_unwind(AssertUnwindSafe(|| -> Result<(), ()> {
        let tree = usvg::Tree::from_data(
            bytes,
            &usvg::Options::default(),
            &usvg::Resolvers::default(),
        )
        .map_err(|_| ())?;
        let mut pixmap = tiny_skia::Pixmap::new(width, height).ok_or(())?;
        resvg::render(&tree, tiny_skia::Transform::identity(), &mut pixmap.as_mut());
        // tiny-skia renders premultiplied RGBA; YaMD's renderer and PNG/JPEG
        // decoders speak straight alpha, so undo the premultiplication here.
        let count = width as usize * height as usize;
        let dst = slice::from_raw_parts_mut(out, count * 4);
        for (i, px) in pixmap.pixels().iter().enumerate() {
            let c = px.demultiply();
            let at = i * 4;
            dst[at] = c.red();
            dst[at + 1] = c.green();
            dst[at + 2] = c.blue();
            dst[at + 3] = c.alpha();
        }
        Ok(())
    }));
    match result {
        Ok(Ok(())) => 0,
        Ok(Err(())) => 1,
        Err(_) => 2,
    }
}
