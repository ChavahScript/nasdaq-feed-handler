//! Vectors and cases taken from docs/SPEC.md (sections 5.4, 6, 7.3) and docs/TESTING.md (sections 5, 6).
//! Expected values are the ones printed there; none is computed by the code under test.

// The hash values are written as in TESTING.md, without separators, so they can be searched for there.
#[allow(clippy::unreadable_literal)]
#[path = "data/g1_data.rs"]
mod g1_data;

use g1_data::{G1, G1_STATE};
use irr_core::{
    Book, Event, ParseError, Reject, Side, level_contribution, message_length, mix64, order_contribution, parse,
};

fn hex(s: &str) -> Vec<u8> {
    let s: String = s.split_whitespace().collect();
    (0..s.len()).step_by(2).map(|i| u8::from_str_radix(&s[i..i + 2], 16).unwrap()).collect()
}

fn g1(n: usize) -> Vec<u8> {
    hex(G1[n - 1])
}

// ---- SPEC 6.1 and 6.2 ----

#[test]
fn mix64_vectors() {
    for (x, want) in [
        (0u64, 0xe220_a839_7b1d_cdaf),
        (1, 0x910a_2dec_8902_5cc1),
        (0x8000_0000_0000_0000, 0x481e_c0a2_12a9_f3db),
        (u64::MAX, 0xe4d9_7177_1b65_2c20),
    ] {
        assert_eq!(mix64(x), want, "mix64({x:#x})");
    }
}

#[test]
fn contribution_rows() {
    let rows: [(u64, u32, u32, u16, Side, u64); 6] = [
        (0x3e9, 100_000, 500, 7, Side::Buy, 0x2519_8a2c_82ce_2046),
        (0x3e9, 100_000, 300, 7, Side::Buy, 0x8db7_a7f5_13c4_d12f),
        (0x3e9, 100_000, 500, 7, Side::Sell, 0x2a30_55e7_7a39_5bc3),
        (0, 0, 0, 0, Side::Buy, 0xf90a_6ba5_e67f_0787),
        (0x8000_0000_0000_0001, 2_000_000_000, 2_147_483_649, 65_534, Side::Sell, 0x4f12_7c5c_4a5f_341e),
        (u64::MAX, u32::MAX, u32::MAX, 65_535, Side::Buy, 0x64e8_03a8_b032_db75),
    ];
    for (r, p, s, l, side, want) in rows {
        assert_eq!(order_contribution(r, p, s, l, side), want, "ref {r:#x}");
    }
}

#[test]
fn level_contribution_matches_the_formula() {
    // SPEC 6.5 written out with mix64 only: w4 = locate * 2^40 + side * 2^32 + price.
    let w4 = (7u64 << 40) + (u64::from(b'B') << 32) + 100_000;
    let want = mix64(mix64(mix64(w4) ^ 0x320) ^ 2);
    assert_eq!(level_contribution(7, Side::Buy, 100_000, 800, 2), want);
}

// ---- SPEC 5.4 golden byte vectors ----

#[test]
fn parse_golden_vectors() {
    let hdr = |locate, tracking, ts| irr_core::Header { locate, tracking, timestamp_ns: ts };
    let ts0 = 34_200_000_000_000u64;

    assert_eq!(parse(&g1(1)), Ok(Event::SystemEvent { h: hdr(0, 0, 10_800_000_000_000), code: b'O' }));
    assert_eq!(
        parse(&g1(2)),
        Ok(Event::StockDirectory {
            h: hdr(7, 0, 10_800_000_001_000),
            stock: *b"IRRA    ",
            market_category: b'N',
            round_lot: 100,
            authenticity: b'P'
        })
    );
    assert_eq!(
        parse(&g1(3)),
        Ok(Event::AddOrder {
            h: hdr(7, 0, ts0 + 1),
            reference: 1001,
            side: Side::Buy,
            shares: 500,
            stock: *b"IRRA    ",
            price: 100_000,
            attributed: false,
            mpid: [0; 4]
        })
    );
    assert_eq!(
        parse(&g1(5)),
        Ok(Event::AddOrder {
            h: hdr(7, 0, ts0 + 3),
            reference: 1003,
            side: Side::Sell,
            shares: 200,
            stock: *b"IRRA    ",
            price: 100_500,
            attributed: true,
            mpid: *b"TEST"
        })
    );
    assert_eq!(
        parse(&g1(7)),
        Ok(Event::OrderExecuted { h: hdr(7, 2, ts0 + 5), reference: 1001, shares: 200, match_number: 5001 })
    );
    assert_eq!(
        parse(&g1(8)),
        Ok(Event::OrderExecutedWithPrice {
            h: hdr(7, 2, ts0 + 6),
            reference: 1003,
            shares: 50,
            match_number: 5002,
            printable: true,
            price: 100_400
        })
    );
    assert_eq!(parse(&g1(9)), Ok(Event::OrderCancel { h: hdr(7, 0, ts0 + 7), reference: 1002, shares: 100 }));
    assert_eq!(parse(&g1(20)), Ok(Event::OrderDelete { h: hdr(7, 0, ts0 + 18), reference: 1003 }));
    assert_eq!(
        parse(&g1(10)),
        Ok(Event::OrderReplace {
            h: hdr(7, 0, ts0 + 8),
            old_reference: 1002,
            new_reference: 1005,
            shares: 400,
            price: 100_100
        })
    );
    assert_eq!(
        parse(&g1(11)),
        Ok(Event::Trade {
            h: hdr(7, 2, ts0 + 9),
            reference: 0,
            side: b'B',
            shares: 25,
            stock: *b"IRRA    ",
            price: 100_300,
            match_number: 5003
        })
    );
    let q = hex(
        "51 00 07 00 02 1f 1a ce d9 f0 14 00 00 00 01 2a 05 f2 00 49 52 52 41 20 20 20 20 00 01 87 cc 00 00 00 00 00 00 13 8e 43",
    );
    assert_eq!(
        parse(&q),
        Ok(Event::CrossTrade {
            h: hdr(7, 2, ts0 + 20),
            shares: 5_000_000_000,
            stock: *b"IRRA    ",
            price: 100_300,
            match_number: 5006,
            cross_type: b'C'
        })
    );
    let b = hex("42 00 07 00 02 1f 1a ce d9 f0 15 00 00 00 00 00 00 13 8a");
    assert_eq!(parse(&b), Ok(Event::BrokenTrade { h: hdr(7, 2, ts0 + 21), match_number: 5002 }));
}

#[test]
fn parse_high_bits_and_all_ones() {
    let hdr = |locate, tracking, ts| irr_core::Header { locate, tracking, timestamp_ns: ts };
    assert_eq!(
        parse(&g1(6)),
        Ok(Event::AddOrder {
            h: hdr(65_534, 1, 34_200_000_000_004),
            reference: 9_223_372_036_854_775_809,
            side: Side::Sell,
            shares: 2_147_483_649,
            stock: *b"IRRB    ",
            price: 2_000_000_000,
            attributed: false,
            mpid: [0; 4]
        })
    );
    let ones = hex(
        "41 ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff 42 ff ff ff ff 5a 5a 5a 5a 5a 5a 5a 5a ff ff ff ff",
    );
    assert_eq!(
        parse(&ones),
        Ok(Event::AddOrder {
            h: hdr(65_535, 65_535, 281_474_976_710_655),
            reference: u64::MAX,
            side: Side::Buy,
            shares: u32::MAX,
            stock: *b"ZZZZZZZZ",
            price: u32::MAX,
            attributed: false,
            mpid: [0; 4]
        })
    );
}

#[test]
fn header_only_types_follow_the_rule() {
    for kind in *b"HYLVWKJhINO" {
        let mut m = vec![kind, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10];
        m.resize(message_length(kind), 0x20);
        match parse(&m) {
            Ok(Event::Other { h, kind: k }) => {
                assert_eq!(k, kind);
                assert_eq!((h.locate, h.tracking, h.timestamp_ns), (258, 772, 5_523_445_909_770));
            }
            other => panic!("type {}: {other:?}", char::from(kind)),
        }
    }
}

#[test]
fn lengths_and_unknown_types() {
    let known = b"SRHYLVWKJhAFECXDUPQBINO";
    assert_eq!(known.len(), 23);
    for t in 0..=255u8 {
        // A type byte of 128 or more must not become a negative index (SPEC 5.3).
        assert_eq!(message_length(t) != 0, known.contains(&t), "type byte {t:#04x}");
        let mut m = vec![0u8; 60];
        m[0] = t;
        if !known.contains(&t) {
            assert_eq!(parse(&m), Err(ParseError::UnknownType));
        }
    }
}

#[test]
fn parse_checks_run_in_order() {
    assert_eq!(parse(&[]), Err(ParseError::Empty));
    assert_eq!(parse(b"?"), Err(ParseError::UnknownType));
    assert_eq!(parse(&[b'A', 0, 0]), Err(ParseError::BadLength));
    let mut a = g1(3);
    a[19] = b'b';
    assert_eq!(parse(&a), Err(ParseError::BadField));
    let mut c = g1(8);
    c[31] = b'X';
    assert_eq!(parse(&c), Err(ParseError::BadField));
    // Length is checked before the field: a short A with a bad side byte is BadLength.
    a.truncate(30);
    assert_eq!(parse(&a), Err(ParseError::BadLength));
}

// ---- TESTING 5.2, 5.3: golden script G1 ----

fn describe(book: &Book, side: Side) -> String {
    match book.best(7, side) {
        None => "none".to_string(),
        Some((price, l)) => format!("{}.{:04} x {} ({})", price / 10_000, price % 10_000, l.shares, l.orders),
    }
}

#[test]
fn g1_state_after_every_message() {
    let mut book = Book::new();
    for (i, (result, live, bid, ask, h, k, v)) in G1_STATE.iter().enumerate() {
        let n = i + 1;
        let outcome = book.apply(&g1(n));
        let got = match outcome {
            Ok(()) => "ok",
            Err(r) => r.name(),
        };
        assert_eq!(got, *result, "result of message {n}");
        assert_eq!(book.live_orders(), *live, "live after {n}");
        assert_eq!(describe(&book, Side::Buy), *bid, "best bid after {n}");
        assert_eq!(describe(&book, Side::Sell), *ask, "best ask after {n}");
        assert_eq!(book.state_hash(), *h, "H after {n}");
        assert_eq!(book.chain(), *k, "K after {n}");
        assert_eq!(book.level_hash(), *v, "V after {n}");
        assert_eq!(book.messages(), n as u64);
        book.check_invariants().unwrap_or_else(|why| panic!("after {n}: {why}"));
    }
}

#[test]
fn g1_counters() {
    let mut book = Book::new();
    for n in 1..=22 {
        let _ = book.apply(&g1(n));
    }
    // SPEC 7.7 expected lines for G1.
    let counts: Vec<(char, u64)> =
        (0..=255u8).filter(|t| book.count(*t) > 0).map(|t| (char::from(t), book.count(t))).collect();
    assert_eq!(
        counts,
        [('A', 5), ('C', 1), ('D', 4), ('E', 3), ('F', 1), ('P', 1), ('R', 1), ('S', 2), ('U', 2), ('X', 2)]
    );
    let got: Vec<u64> = Reject::ALL.iter().map(|r| book.rejects(*r)).collect();
    assert_eq!(got, [0, 0, 0, 1, 1, 1, 2, 1]); // empty bad_length bad_field zero_shares unknown_ref locate_mismatch dup_ref over_reduce
    assert_eq!(book.unknown_types(), 0);
}

#[test]
fn unsigned_traps_alone() {
    // T3.19: messages 6 and 19 of G1 alone.
    let mut book = Book::new();
    book.apply(&g1(6)).unwrap();
    assert_eq!(book.state_hash(), 0x4f12_7c5c_4a5f_341e);
    book.apply(&g1(19)).unwrap();
    assert_eq!(book.state_hash(), 0);
}

#[test]
fn all_ones_add() {
    // T3.14: the all-ones Add has contribution 64e803a8b032db75 and one live order.
    let ones = hex(
        "41 ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff 42 ff ff ff ff 5a 5a 5a 5a 5a 5a 5a 5a ff ff ff ff",
    );
    let mut book = Book::new();
    book.apply(&ones).unwrap();
    assert_eq!(book.state_hash(), 0x64e8_03a8_b032_db75);
    assert_eq!(book.live_orders(), 1);
}

// ---- TESTING 6: order of the checks (T3.10) ----

fn header(kind: u8, locate: u16) -> Vec<u8> {
    let mut m = vec![kind];
    m.extend_from_slice(&locate.to_be_bytes());
    m.extend_from_slice(&[0, 0, 0, 0, 0, 0, 0, 1]);
    m
}

fn add(locate: u16, reference: u64, side: u8, shares: u32) -> Vec<u8> {
    let mut m = header(b'A', locate);
    m.extend_from_slice(&reference.to_be_bytes());
    m.push(side);
    m.extend_from_slice(&shares.to_be_bytes());
    m.extend_from_slice(b"IRRA    ");
    m.extend_from_slice(&100_000u32.to_be_bytes());
    m
}

fn reduce(kind: u8, locate: u16, reference: u64, shares: u32) -> Vec<u8> {
    let mut m = header(kind, locate);
    m.extend_from_slice(&reference.to_be_bytes());
    m.extend_from_slice(&shares.to_be_bytes());
    if kind == b'E' {
        m.extend_from_slice(&[0; 8]);
    }
    m
}

fn delete(locate: u16, reference: u64) -> Vec<u8> {
    let mut m = header(b'D', locate);
    m.extend_from_slice(&reference.to_be_bytes());
    m
}

fn replace(locate: u16, old: u64, new: u64, shares: u32, price: u32) -> Vec<u8> {
    let mut m = header(b'U', locate);
    m.extend_from_slice(&old.to_be_bytes());
    m.extend_from_slice(&new.to_be_bytes());
    m.extend_from_slice(&shares.to_be_bytes());
    m.extend_from_slice(&price.to_be_bytes());
    m
}

fn book_with(live: &[u64]) -> Book {
    let mut book = Book::new();
    for &r in live {
        book.apply(&add(7, r, b'B', 100)).unwrap();
    }
    book
}

#[test]
fn order_of_the_checks() {
    let cases: Vec<(&str, Vec<u64>, Vec<u8>, Reject)> = vec![
        ("X ref 5, 0 shares", vec![], reduce(b'X', 7, 5, 0), Reject::ZeroShares),
        ("E ref 2, locate 9", vec![1], reduce(b'E', 9, 2, 10), Reject::UnknownRef),
        ("E ref 1, 500 shares, locate 9", vec![1], reduce(b'E', 9, 1, 500), Reject::LocateMismatch),
        ("U 5 to 6, 0 shares", vec![], replace(7, 5, 6, 0, 1), Reject::ZeroShares),
        ("U 5 to 1", vec![1], replace(7, 5, 1, 10, 1), Reject::UnknownRef),
        ("U 1 to 2, locate 9", vec![1, 2], replace(9, 1, 2, 10, 1), Reject::LocateMismatch),
        ("U 1 to 1", vec![1], replace(7, 1, 1, 10, 1), Reject::DupRef),
        ("A ref 1, 0 shares", vec![1], add(7, 1, b'B', 0), Reject::ZeroShares),
        ("D ref 1, locate 9", vec![1], delete(9, 1), Reject::LocateMismatch),
        ("A ref 1, side b", vec![], add(7, 1, b'b', 100), Reject::BadField),
        ("D with 18 bytes", vec![1], delete(7, 1)[..18].to_vec(), Reject::BadLength),
    ];
    for (name, live, msg, want) in cases {
        let mut book = book_with(&live);
        let (h, v) = (book.state_hash(), book.level_hash());
        assert_eq!(book.apply(&msg), Err(want), "{name}");
        for r in Reject::ALL {
            assert_eq!(book.rejects(r), u64::from(r == want), "{name}: count of {}", r.name());
        }
        // A refused message leaves the book and V alone; K still moves.
        assert_eq!((book.state_hash(), book.level_hash(), book.live_orders()), (h, v, live.len()), "{name}");
        assert_eq!(book.messages(), live.len() as u64 + 1);
    }
}

#[test]
fn empty_and_unknown_messages() {
    let mut book = Book::new();
    assert_eq!(book.apply(&[]), Err(Reject::Empty));
    assert_eq!(book.apply(&[0xC8, 1, 2, 3]), Ok(())); // unknown type, high bit set: not a reject
    assert_eq!(book.unknown_types(), 1);
    assert_eq!(book.rejects(Reject::Empty), 1);
    assert_eq!(book.messages(), 2);
    assert_ne!(book.chain(), 0, "K moves for every message");
    let all_types: u64 = (0..=255u8).map(|t| book.count(t)).sum();
    assert_eq!(all_types, 0, "neither is counted by type");
}

// ---- levels (T3.11 to T3.13, without queue order) ----

#[test]
fn replace_keeps_side_and_locate() {
    let mut book = Book::new();
    book.apply(&add(7, 1, b'S', 10)).unwrap();
    book.apply(&add(7, 2, b'S', 20)).unwrap();
    book.apply(&replace(7, 1, 3, 30, 100_000)).unwrap();
    assert_eq!(book.best(7, Side::Sell).map(|(p, l)| (p, l.shares, l.orders)), Some((100_000, 50, 2)));
    assert!(book.best(7, Side::Buy).is_none());
    // The replacement is a live order of the original's side and locate.
    assert_eq!(book.apply(&reduce(b'X', 7, 3, 30)), Ok(()));
    assert_eq!(book.apply(&reduce(b'X', 7, 1, 1)), Err(Reject::UnknownRef));
    book.check_invariants().unwrap();
}

#[test]
fn last_share_removes_the_level_and_the_best_moves() {
    let mut book = Book::new();
    for (r, price) in [(1u64, 100_100u32), (2, 100_000)] {
        let mut m = add(7, r, b'B', 100);
        m[32..36].copy_from_slice(&price.to_be_bytes());
        book.apply(&m).unwrap();
    }
    assert_eq!(book.best(7, Side::Buy).map(|(p, _)| p), Some(100_100));
    book.apply(&reduce(b'E', 7, 1, 100)).unwrap();
    assert_eq!(book.best(7, Side::Buy).map(|(p, _)| p), Some(100_000));
    assert_eq!(book.live_orders(), 1);
    book.check_invariants().unwrap();
}

// ---- T3.05, T3.15: random inputs ----

struct Rng(u64);
impl Rng {
    fn next(&mut self) -> u64 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        self.0
    }
    fn below(&mut self, n: u64) -> u64 {
        self.next() % n
    }
}

#[test]
fn h_does_not_depend_on_insertion_order() {
    // 50 orders in 100 random orders: the same H each time.
    let mut rng = Rng(0x9E37_79B9_7F4A_7C15);
    let orders: Vec<(u64, u32, u32, u16, u8)> = (0..50)
        .map(|i| {
            (
                1000 + i,
                90_000 + rng.below(20) as u32 * 100,
                1 + rng.below(500) as u32,
                1 + rng.below(5) as u16,
                if rng.below(2) == 0 { b'B' } else { b'S' },
            )
        })
        .collect();
    let mut hashes = std::collections::BTreeSet::new();
    for _ in 0..100 {
        let mut order = orders.clone();
        for i in (1..order.len()).rev() {
            order.swap(i, rng.below(i as u64 + 1) as usize);
        }
        let mut book = Book::new();
        for (r, price, shares, locate, side) in order {
            let mut m = add(locate, r, side, shares);
            m[32..36].copy_from_slice(&price.to_be_bytes());
            book.apply(&m).unwrap();
        }
        hashes.insert((book.state_hash(), book.level_hash()));
    }
    assert_eq!(hashes.len(), 1);
}

#[test]
fn random_flows_keep_the_invariants() {
    // 200 flows of 2,000 messages drawn without tracking what is live: 40 references, 3 locates, 10 prices,
    // shares 0 to 200, all seven book types, so a large part is rejected.
    let mut rng = Rng(0x2545_F491_4F6C_DD1D);
    for flow in 0..200 {
        let mut book = Book::new();
        for step in 0..2000 {
            let locate = 1 + rng.below(3) as u16;
            let r = 1 + rng.below(40);
            let shares = rng.below(201) as u32;
            let msg = match rng.below(7) {
                0 => add(locate, r, b'B', shares),
                1 => {
                    let mut m = add(locate, r, b'S', shares);
                    m[32..36].copy_from_slice(&(100_000 + 100 * rng.below(10) as u32).to_be_bytes());
                    m
                }
                2 => reduce(b'E', locate, r, shares),
                3 => {
                    let mut m = reduce(b'E', locate, r, shares);
                    m[0] = b'C';
                    m.extend_from_slice(&[b'Y', 0, 1, 0, 0]);
                    m
                }
                4 => reduce(b'X', locate, r, shares),
                5 => delete(locate, r),
                _ => replace(locate, r, 1 + rng.below(40), shares, 100_000 + 100 * rng.below(10) as u32),
            };
            let _ = book.apply(&msg);
            if let Err(why) = book.check_invariants() {
                panic!("flow {flow}, message {step}: {why}");
            }
        }
    }
}
