use fearless_simd::{Simd, f32x8, prelude::*};
use filtra_types::EdgeMode;

use crate::dispatch::dispatch;
use crate::simd::{for_each_output_chunk, pack, premultiply, unpack, unpremultiply};
use crate::{Convolution, IntRect, Source, Target};

/// `feConvolveMatrix`, in pixels.
pub fn convolve_matrix(src: Source<'_>, dst: Target<'_>, convolution: &Convolution) {
    let [columns, rows] = convolution.size;
    let [target_x, target_y] = convolution.target;

    assert_eq!(
        Some(convolution.weights.len() as u64),
        u64::from(columns).checked_mul(u64::from(rows)),
        "the number of weights doesn't match the size"
    );
    assert!(
        target_x < columns && target_y < rows,
        "the target is outside the weights"
    );

    dispatch!(simd => convolve_matrix_inner(simd, src, dst, convolution));
}

#[inline(always)]
fn convolve_matrix_inner<S: Simd>(
    simd: S,
    src: Source<'_>,
    mut dst: Target<'_>,
    convolution: &Convolution,
) {
    let rect = dst.rect();

    if rect.is_empty() {
        return;
    }

    // The rows of the input that the weights cover, extended by the edge mode, are kept as
    // channel planes of `f32` in a ring with one slot per row of weights. Each chunk of 8 output
    // pixels then sums its weighted neighbors in registers.
    let [columns, rows] = convolution.size.map(|n| n as usize);
    let height = rect.height() as usize;
    let input = ExtendedRows::new(rect, convolution);
    let slot_len = 4 * input.stride;
    let mut cache = vec![0.0; rows * slot_len];
    let mut held = vec![None; rows];
    let preserve_alpha = convolution.preserve_alpha;
    let channels = if preserve_alpha { 3 } else { 4 };
    let bias = f32x8::splat(simd, convolution.bias);
    let mut slots = vec![0; rows];
    // Rows are converted in whole chunks, so the pixels past the width stay transparent.
    let mut pixels = vec![0; input.width.next_multiple_of(8) * 4];

    for (y, (_, output)) in dst.rows_mut().enumerate() {
        for (i, slot) in slots.iter_mut().enumerate() {
            let row = y + i;
            let input_row = extend(
                row as i64 - i64::from(convolution.target[1]),
                height,
                convolution.edge_mode,
            );
            let index = row % rows;

            if held[index] != Some(input_row) {
                let planes = &mut cache[index * slot_len..][..slot_len];
                input.fill(simd, src, input_row, &mut pixels, planes, preserve_alpha);
                held[index] = Some(input_row);
            }

            *slot = index * slot_len;
        }

        let center = slots[convolution.target[1] as usize] + 3 * input.stride + input.target_x;

        for_each_output_chunk(output, {
            #[inline(always)]
            |i, output: &mut [u8; 32]| {
                let x = 8 * i;
                let mut sums = [f32x8::splat(simd, 0.0); 4];

                for (&slot, weights) in slots.iter().zip(convolution.weights.chunks_exact(columns))
                {
                    // Slicing each plane once per row of weights leaves one bounds check per
                    // weight instead of one per load.
                    let windows: [&[f32]; 4] = core::array::from_fn(|channel| {
                        &cache[slot + channel * input.stride + x..][..columns + 7]
                    });

                    for (j, &weight) in weights.iter().enumerate() {
                        if weight == 0.0 {
                            continue;
                        }

                        let weight = f32x8::splat(simd, weight);

                        for (sum, window) in sums.iter_mut().zip(&windows).take(channels) {
                            *sum = f32x8::from_slice(simd, &window[j..j + 8]).mul_add(weight, *sum);
                        }
                    }
                }

                let [r, g, b, a] = sums;
                let pixels = if preserve_alpha {
                    let alpha = f32x8::from_slice(simd, &cache[center + x..][..8]);
                    premultiply([r + bias, g + bias, b + bias, alpha])
                } else {
                    let alpha = (a + bias).max(0.0).min(1.0);
                    let bias = bias * alpha;
                    let color = {
                        #[inline(always)]
                        |sum: f32x8<S>| (sum + bias).max(0.0).min(alpha) * 255.0
                    };
                    [color(r), color(g), color(b), alpha * 255.0]
                };

                pack(pixels, output);
            }
        });
    }
}

struct ExtendedRows {
    rect: IntRect,
    width: usize,
    extended: usize,
    // Leaves room for reading a full chunk past the last pixel.
    stride: usize,
    target_x: usize,
    edge_mode: EdgeMode,
}

impl ExtendedRows {
    fn new(rect: IntRect, convolution: &Convolution) -> Self {
        let width = rect.width() as usize;
        let extended = width + convolution.size[0] as usize - 1;

        Self {
            rect,
            width,
            extended,
            stride: extended + 8,
            target_x: convolution.target[0] as usize,
            edge_mode: convolution.edge_mode,
        }
    }

    #[inline(always)]
    fn fill<S: Simd>(
        &self,
        simd: S,
        src: Source<'_>,
        row: Option<usize>,
        pixels: &mut [u8],
        planes: &mut [f32],
        preserve_alpha: bool,
    ) {
        planes.fill(0.0);

        let Some(row) = row else {
            return;
        };

        let y = i64::from(self.rect.y0) + row as i64;
        src.copy_row(y, self.rect.x0.into(), &mut pixels[..self.width * 4]);

        for (k, chunk) in pixels.as_chunks::<32>().0.iter().enumerate() {
            let start = self.target_x + 8 * k;
            let channels = unpack(simd, chunk);
            let values = if preserve_alpha {
                unpremultiply(channels)
            } else {
                let [r, g, b, a] = channels;
                let scale = 1.0 / 255.0;
                [r * scale, g * scale, b * scale, a * scale]
            };

            for (channel, value) in values.into_iter().enumerate() {
                value.store_slice(&mut planes[channel * self.stride + start..][..8]);
            }
        }

        let border = (0..self.target_x).chain(self.target_x + self.width..self.extended);

        for column in border {
            let x = column as i64 - self.target_x as i64;
            let Some(x) = extend(x, self.width, self.edge_mode) else {
                continue;
            };

            for channel in 0..4 {
                let plane = &mut planes[channel * self.stride..][..self.stride];
                plane[column] = plane[self.target_x + x];
            }
        }
    }
}

fn extend(index: i64, len: usize, edge_mode: EdgeMode) -> Option<usize> {
    let len = len as i64;

    if (0..len).contains(&index) {
        return Some(index as usize);
    }

    let index = match edge_mode {
        EdgeMode::Duplicate => index.clamp(0, len - 1),
        EdgeMode::Wrap => index.rem_euclid(len),
        EdgeMode::Mirror => match index.rem_euclid(2 * len) {
            reflected if reflected < len => reflected,
            reflected => 2 * len - 1 - reflected,
        },
        EdgeMode::None => return None,
    };

    Some(index as usize)
}
