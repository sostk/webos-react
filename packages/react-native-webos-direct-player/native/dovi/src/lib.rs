// SPDX-License-Identifier: MIT
use dolby_vision::rpu::{dovi_rpu::DoviRpu, ConversionMode};

fn convert(nal: &[u8]) -> Option<Vec<u8>> {
    let mut rpu = DoviRpu::parse_unspec62_nalu(nal).ok()?;
    rpu.convert_with_mode(ConversionMode::To81).ok()?;
    rpu.write_hevc_unspec62_nalu().ok()
}

/// Rewrites a Dolby Vision metadata NAL unit (type 62) for profile 8.1 into `out`.
/// Returns its size, or 0 if it can't be converted or doesn't fit.
///
/// # Safety
/// `nal` must hold `len` bytes and `out` `room` bytes.
#[no_mangle]
pub unsafe extern "C" fn direct_dovi_to81(nal: *const u8, len: usize, out: *mut u8, room: usize) -> usize {
    match convert(std::slice::from_raw_parts(nal, len)) {
        Some(made) if made.len() <= room => {
            std::ptr::copy_nonoverlapping(made.as_ptr(), out, made.len());
            made.len()
        }
        _ => 0,
    }
}
