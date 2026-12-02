//! The hash arithmetic of SPEC 6.1, 6.2 and 6.5. Everything is unsigned 64-bit and wraps.

use crate::itch::Side;

/// `SplitMix64` output step (SPEC 6.1). A bijection on `u64`.
#[must_use]
pub const fn mix64(x: u64) -> u64 {
    let z1 = x.wrapping_add(0x9E37_79B9_7F4A_7C15);
    let z2 = (z1 ^ (z1 >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
    let z3 = (z2 ^ (z2 >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
    z3 ^ (z3 >> 31)
}

/// What one live order adds to H (SPEC 6.2).
#[must_use]
pub const fn order_contribution(reference: u64, price: u32, shares: u32, locate: u16, side: Side) -> u64 {
    let w2 = ((price as u64) << 32) | shares as u64;
    let w3 = ((locate as u64) << 8) | side as u64;
    let a = mix64(reference);
    let b = mix64(a ^ w2);
    mix64(b ^ w3)
}

/// What one non-empty price level adds to V (SPEC 6.5).
#[must_use]
pub const fn level_contribution(locate: u16, side: Side, price: u32, shares: u64, orders: u64) -> u64 {
    let w4 = ((locate as u64) << 40) | ((side as u64) << 32) | price as u64;
    mix64(mix64(mix64(w4) ^ shares) ^ orders)
}
