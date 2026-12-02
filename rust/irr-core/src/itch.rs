//! ITCH 5.0 message parser (SPEC 4 and 5). Bytes in, one event out; no state, no allocation.

/// Side of an order, held as its ASCII byte so that it can go straight into a hash input.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(u8)]
pub enum Side {
    /// `B`
    Buy = b'B',
    /// `S`
    Sell = b'S',
}

impl Side {
    /// `B` or `S`, nothing else.
    #[must_use]
    pub const fn from_byte(b: u8) -> Option<Side> {
        match b {
            b'B' => Some(Side::Buy),
            b'S' => Some(Side::Sell),
            _ => None,
        }
    }
}

/// The 11 bytes every message starts with after the type (SPEC 4.2).
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Header {
    /// Per-day instrument number.
    pub locate: u16,
    /// Nasdaq internal tracking number.
    pub tracking: u16,
    /// Nanoseconds since midnight (6 bytes on the wire).
    pub timestamp_ns: u64,
}

/// One decoded message. Only the book-relevant types carry every field; the others carry what SPEC 5.1 lists.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[allow(missing_docs)] // field names are the names of SPEC 4.4
pub enum Event {
    SystemEvent {
        h: Header,
        code: u8,
    },
    StockDirectory {
        h: Header,
        stock: [u8; 8],
        market_category: u8,
        round_lot: u32,
        authenticity: u8,
    },
    AddOrder {
        h: Header,
        reference: u64,
        side: Side,
        shares: u32,
        stock: [u8; 8],
        price: u32,
        attributed: bool,
        mpid: [u8; 4],
    },
    OrderExecuted {
        h: Header,
        reference: u64,
        shares: u32,
        match_number: u64,
    },
    OrderExecutedWithPrice {
        h: Header,
        reference: u64,
        shares: u32,
        match_number: u64,
        printable: bool,
        price: u32,
    },
    OrderCancel {
        h: Header,
        reference: u64,
        shares: u32,
    },
    OrderDelete {
        h: Header,
        reference: u64,
    },
    OrderReplace {
        h: Header,
        old_reference: u64,
        new_reference: u64,
        shares: u32,
        price: u32,
    },
    Trade {
        h: Header,
        reference: u64,
        side: u8,
        shares: u32,
        stock: [u8; 8],
        price: u32,
        match_number: u64,
    },
    CrossTrade {
        h: Header,
        shares: u64,
        stock: [u8; 8],
        price: u32,
        match_number: u64,
        cross_type: u8,
    },
    BrokenTrade {
        h: Header,
        match_number: u64,
    },
    Other {
        h: Header,
        kind: u8,
    },
}

/// Why a message was not parsed. The order is the order of the checks in SPEC 5.2.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ParseError {
    /// Zero bytes.
    Empty,
    /// The type byte is none of the 23.
    UnknownType,
    /// The size differs from SPEC 4.3.
    BadLength,
    /// Side byte of `A`/`F`, or printable byte of `C`, out of range.
    BadField,
}

/// Length of a message of this type (SPEC 4.3); 0 for an unknown type.
#[must_use]
pub const fn message_length(kind: u8) -> usize {
    match kind {
        b'S' | b'W' => 12,
        b'R' => 39,
        b'H' => 25,
        b'Y' | b'N' => 20,
        b'L' => 26,
        b'V' | b'J' | b'U' => 35,
        b'K' => 28,
        b'h' => 21,
        b'A' | b'C' => 36,
        b'F' | b'Q' => 40,
        b'E' => 31,
        b'X' => 23,
        b'D' | b'B' => 19,
        b'P' => 44,
        b'I' => 50,
        b'O' => 48,
        _ => 0,
    }
}

fn array<const N: usize>(m: &[u8], at: usize) -> [u8; N] {
    let mut a = [0u8; N];
    a.copy_from_slice(&m[at..at + N]);
    a
}

fn u16_at(m: &[u8], at: usize) -> u16 {
    u16::from_be_bytes(array(m, at))
}

fn u32_at(m: &[u8], at: usize) -> u32 {
    u32::from_be_bytes(array(m, at))
}

fn u64_at(m: &[u8], at: usize) -> u64 {
    u64::from_be_bytes(array(m, at))
}

/// The 6-byte timestamp. A 64-bit load here would read two bytes of the next field (SPEC 4.6).
fn u48_at(m: &[u8], at: usize) -> u64 {
    let mut a = [0u8; 8];
    a[2..].copy_from_slice(&m[at..at + 6]);
    u64::from_be_bytes(a)
}

/// Parse one message (SPEC 5.2). The checks run in this order: empty, unknown type, length, fields.
///
/// # Errors
///
/// Returns the first check that fails.
pub fn parse(m: &[u8]) -> Result<Event, ParseError> {
    let Some(&kind) = m.first() else { return Err(ParseError::Empty) };
    let want = message_length(kind);
    if want == 0 {
        return Err(ParseError::UnknownType);
    }
    if m.len() != want {
        return Err(ParseError::BadLength);
    }
    let h = Header { locate: u16_at(m, 1), tracking: u16_at(m, 3), timestamp_ns: u48_at(m, 5) };
    Ok(match kind {
        b'S' => Event::SystemEvent { h, code: m[11] },
        b'R' => Event::StockDirectory {
            h,
            stock: array(m, 11),
            market_category: m[19],
            round_lot: u32_at(m, 21),
            authenticity: m[29],
        },
        b'A' | b'F' => {
            let side = Side::from_byte(m[19]).ok_or(ParseError::BadField)?;
            let attributed = kind == b'F';
            Event::AddOrder {
                h,
                reference: u64_at(m, 11),
                side,
                shares: u32_at(m, 20),
                stock: array(m, 24),
                price: u32_at(m, 32),
                attributed,
                mpid: if attributed { array(m, 36) } else { [0; 4] },
            }
        }
        b'E' => {
            Event::OrderExecuted { h, reference: u64_at(m, 11), shares: u32_at(m, 19), match_number: u64_at(m, 23) }
        }
        b'C' => {
            let printable = match m[31] {
                b'Y' => true,
                b'N' => false,
                _ => return Err(ParseError::BadField),
            };
            Event::OrderExecutedWithPrice {
                h,
                reference: u64_at(m, 11),
                shares: u32_at(m, 19),
                match_number: u64_at(m, 23),
                printable,
                price: u32_at(m, 32),
            }
        }
        b'X' => Event::OrderCancel { h, reference: u64_at(m, 11), shares: u32_at(m, 19) },
        b'D' => Event::OrderDelete { h, reference: u64_at(m, 11) },
        b'U' => Event::OrderReplace {
            h,
            old_reference: u64_at(m, 11),
            new_reference: u64_at(m, 19),
            shares: u32_at(m, 27),
            price: u32_at(m, 31),
        },
        b'P' => Event::Trade {
            h,
            reference: u64_at(m, 11),
            side: m[19],
            shares: u32_at(m, 20),
            stock: array(m, 24),
            price: u32_at(m, 32),
            match_number: u64_at(m, 36),
        },
        b'Q' => Event::CrossTrade {
            h,
            shares: u64_at(m, 11),
            stock: array(m, 19),
            price: u32_at(m, 27),
            match_number: u64_at(m, 31),
            cross_type: m[39],
        },
        b'B' => Event::BrokenTrade { h, match_number: u64_at(m, 11) },
        _ => Event::Other { h, kind },
    })
}
