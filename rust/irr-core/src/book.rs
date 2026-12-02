//! Order book with the state hash H, the chain K and the level hash V (SPEC 6 and 7).
//!
//! Orders are looked up by reference in a hash map. Levels are one `BTreeMap` per (locate, side), keyed by
//! price and holding only the total and the count: queue order inside a level is not needed for any hash, so
//! it is not kept (SPEC 7.5 invariants 1 to 5 hold; the queue view of 7.2 is not provided).

use std::collections::{BTreeMap, HashMap};
use std::hash::{BuildHasherDefault, Hasher};

use crate::itch::{Event, ParseError, Side, parse};
use crate::mix::{level_contribution, mix64, order_contribution};

/// Why a message was refused (SPEC 7.3). A refused message leaves the book and H as they were; K still moves.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Reject {
    /// Zero bytes.
    Empty,
    /// Wrong size for the type.
    BadLength,
    /// Bad side or printable byte.
    BadField,
    /// An add, execution, cancel or replace with zero shares.
    ZeroShares,
    /// The reference is not live.
    UnknownRef,
    /// The message's locate differs from the order's.
    LocateMismatch,
    /// The (new) reference is already live.
    DupRef,
    /// More shares than remain.
    OverReduce,
}

impl Reject {
    /// Every reason, in the fixed order of the printed `rejects` line (SPEC 7.7).
    pub const ALL: [Reject; 8] = [
        Reject::Empty,
        Reject::BadLength,
        Reject::BadField,
        Reject::ZeroShares,
        Reject::UnknownRef,
        Reject::LocateMismatch,
        Reject::DupRef,
        Reject::OverReduce,
    ];

    /// Name used in the printed line.
    #[must_use]
    pub const fn name(self) -> &'static str {
        match self {
            Reject::Empty => "empty",
            Reject::BadLength => "bad_length",
            Reject::BadField => "bad_field",
            Reject::ZeroShares => "zero_shares",
            Reject::UnknownRef => "unknown_ref",
            Reject::LocateMismatch => "locate_mismatch",
            Reject::DupRef => "dup_ref",
            Reject::OverReduce => "over_reduce",
        }
    }
}

/// Total shares and number of orders at one price.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Level {
    /// Sum of the remaining shares of the orders at this price.
    pub shares: u64,
    /// How many orders rest at this price.
    pub orders: u64,
}

#[derive(Clone, Copy, Debug)]
struct Order {
    locate: u16,
    side: Side,
    price: u32,
    shares: u32,
}

impl Order {
    const fn contribution(&self, reference: u64) -> u64 {
        order_contribution(reference, self.price, self.shares, self.locate, self.side)
    }
}

/// References are arbitrary 64-bit numbers, so they are mixed by `mix64` instead of `SipHash`.
#[derive(Default)]
struct RefHasher(u64);

impl Hasher for RefHasher {
    fn finish(&self) -> u64 {
        self.0
    }
    fn write(&mut self, bytes: &[u8]) {
        for &b in bytes {
            self.0 = mix64(self.0 ^ u64::from(b));
        }
    }
    fn write_u64(&mut self, n: u64) {
        self.0 = mix64(n);
    }
    fn write_u32(&mut self, n: u32) {
        self.0 = mix64(u64::from(n));
    }
}

type Orders = HashMap<u64, Order, BuildHasherDefault<RefHasher>>;

/// The book and the counters that go with it.
pub struct Book {
    orders: Orders,
    /// Key `locate * 2 + side` (0 buy, 1 sell); only (locate, side) pairs that were ever used are present.
    levels: HashMap<u32, BTreeMap<u32, Level>, BuildHasherDefault<RefHasher>>,
    h: u64,
    k: u64,
    messages: u64,
    rejects: [u64; 8],
    unknown_types: u64,
    types: [u64; 256],
}

impl Default for Book {
    fn default() -> Self {
        Self::new()
    }
}

const fn side_index(side: Side) -> usize {
    match side {
        Side::Buy => 0,
        Side::Sell => 1,
    }
}

const fn slot(locate: u16, side: Side) -> u32 {
    (locate as u32) * 2 + side_index(side) as u32
}

impl Book {
    /// An empty book: H = 0, K = 0.
    #[must_use]
    pub fn new() -> Self {
        Book {
            orders: Orders::default(),
            levels: HashMap::default(),
            h: 0,
            k: 0,
            messages: 0,
            rejects: [0; 8],
            unknown_types: 0,
            types: [0; 256],
        }
    }

    /// Parse and apply one message. K advances after every message, accepted or not (SPEC 6.4).
    ///
    /// # Errors
    ///
    /// The reason, if the message was refused (SPEC 7.3).
    pub fn apply(&mut self, msg: &[u8]) -> Result<(), Reject> {
        self.messages += 1;
        let result = self.dispatch(msg);
        self.k = mix64(self.k ^ self.h);
        if let Err(reason) = result {
            self.rejects[Reject::ALL.iter().position(|r| *r == reason).unwrap_or(0)] += 1;
        }
        result
    }

    fn dispatch(&mut self, msg: &[u8]) -> Result<(), Reject> {
        let parsed = parse(msg);
        match parsed {
            Err(ParseError::Empty) => Err(Reject::Empty),
            // Not a reject: nothing changes and only the unknown-type counter moves (SPEC 7.3).
            Err(ParseError::UnknownType) => {
                self.unknown_types += 1;
                Ok(())
            }
            // The other three are known types, counted whether or not they are accepted (SPEC 7.7).
            Err(ParseError::BadLength) => {
                self.types[usize::from(msg[0])] += 1;
                Err(Reject::BadLength)
            }
            Err(ParseError::BadField) => {
                self.types[usize::from(msg[0])] += 1;
                Err(Reject::BadField)
            }
            Ok(event) => {
                self.types[usize::from(msg[0])] += 1;
                self.apply_event(event)
            }
        }
    }

    fn apply_event(&mut self, event: Event) -> Result<(), Reject> {
        match event {
            Event::AddOrder { h, reference, side, shares, price, .. } => {
                if shares == 0 {
                    return Err(Reject::ZeroShares);
                }
                if self.orders.contains_key(&reference) {
                    return Err(Reject::DupRef);
                }
                self.insert(reference, Order { locate: h.locate, side, price, shares });
                Ok(())
            }
            Event::OrderExecuted { h, reference, shares, .. }
            | Event::OrderExecutedWithPrice { h, reference, shares, .. }
            | Event::OrderCancel { h, reference, shares } => self.reduce(h.locate, reference, shares),
            Event::OrderDelete { h, reference } => {
                let order = *self.orders.get(&reference).ok_or(Reject::UnknownRef)?;
                if order.locate != h.locate {
                    return Err(Reject::LocateMismatch);
                }
                self.remove(reference, order);
                Ok(())
            }
            Event::OrderReplace { h, old_reference, new_reference, shares, price } => {
                if shares == 0 {
                    return Err(Reject::ZeroShares);
                }
                let old = *self.orders.get(&old_reference).ok_or(Reject::UnknownRef)?;
                if old.locate != h.locate {
                    return Err(Reject::LocateMismatch);
                }
                // The original counts as live, so replacing an order by itself is a duplicate.
                if self.orders.contains_key(&new_reference) {
                    return Err(Reject::DupRef);
                }
                self.remove(old_reference, old);
                self.insert(new_reference, Order { price, shares, ..old });
                Ok(())
            }
            // System events, directory, trades, crosses, broken trades and everything else do not touch the book.
            _ => Ok(()),
        }
    }

    fn reduce(&mut self, locate: u16, reference: u64, shares: u32) -> Result<(), Reject> {
        if shares == 0 {
            return Err(Reject::ZeroShares);
        }
        let order = *self.orders.get(&reference).ok_or(Reject::UnknownRef)?;
        if order.locate != locate {
            return Err(Reject::LocateMismatch);
        }
        if shares > order.shares {
            return Err(Reject::OverReduce);
        }
        if shares == order.shares {
            self.remove(reference, order);
            return Ok(());
        }
        let left = Order { shares: order.shares - shares, ..order };
        self.h = self.h.wrapping_sub(order.contribution(reference)).wrapping_add(left.contribution(reference));
        if let Some(level) = self.levels.get_mut(&slot(order.locate, order.side)).and_then(|p| p.get_mut(&order.price))
        {
            level.shares -= u64::from(shares);
        }
        self.orders.insert(reference, left);
        Ok(())
    }

    fn insert(&mut self, reference: u64, order: Order) {
        self.h = self.h.wrapping_add(order.contribution(reference));
        let level = self
            .levels
            .entry(slot(order.locate, order.side))
            .or_default()
            .entry(order.price)
            .or_insert(Level { shares: 0, orders: 0 });
        level.shares += u64::from(order.shares);
        level.orders += 1;
        self.orders.insert(reference, order);
    }

    fn remove(&mut self, reference: u64, order: Order) {
        self.h = self.h.wrapping_sub(order.contribution(reference));
        if let Some(side) = self.levels.get_mut(&slot(order.locate, order.side))
            && let Some(level) = side.get_mut(&order.price)
        {
            level.shares -= u64::from(order.shares);
            level.orders -= 1;
            if level.orders == 0 {
                side.remove(&order.price);
            }
        }
        self.orders.remove(&reference);
    }

    /// Messages applied so far, rejected ones included.
    #[must_use]
    pub fn messages(&self) -> u64 {
        self.messages
    }

    /// H: sum of the contributions of the live orders (SPEC 6.3).
    #[must_use]
    pub fn state_hash(&self) -> u64 {
        self.h
    }

    /// K: chain over every H (SPEC 6.4).
    #[must_use]
    pub fn chain(&self) -> u64 {
        self.k
    }

    /// V, computed from scratch over every non-empty level (SPEC 6.5).
    #[must_use]
    pub fn level_hash(&self) -> u64 {
        let mut v = 0u64;
        for (&key, prices) in &self.levels {
            let locate = (key / 2) as u16;
            let side = if key % 2 == 0 { Side::Buy } else { Side::Sell };
            for (&price, level) in prices {
                v = v.wrapping_add(level_contribution(locate, side, price, level.shares, level.orders));
            }
        }
        v
    }

    /// H recomputed from every live order, for checks.
    #[must_use]
    pub fn state_hash_from_scratch(&self) -> u64 {
        self.orders.iter().fold(0u64, |h, (&r, o)| h.wrapping_add(o.contribution(r)))
    }

    /// Number of live orders.
    #[must_use]
    pub fn live_orders(&self) -> usize {
        self.orders.len()
    }

    /// Best price and its level for this locate and side: highest bid, lowest ask.
    #[must_use]
    pub fn best(&self, locate: u16, side: Side) -> Option<(u32, Level)> {
        let prices = self.levels.get(&slot(locate, side))?;
        let entry = match side {
            Side::Buy => prices.last_key_value(),
            Side::Sell => prices.first_key_value(),
        };
        entry.map(|(&p, &l)| (p, l))
    }

    /// Rejects counted for this reason.
    #[must_use]
    pub fn rejects(&self, reason: Reject) -> u64 {
        Reject::ALL.iter().position(|r| *r == reason).map_or(0, |i| self.rejects[i])
    }

    /// Messages whose type byte is none of the 23.
    #[must_use]
    pub fn unknown_types(&self) -> u64 {
        self.unknown_types
    }

    /// Messages of this known type, accepted or not.
    #[must_use]
    pub fn count(&self, type_byte: u8) -> u64 {
        self.types[usize::from(type_byte)]
    }

    /// SPEC 7.5 without the queue order: H equals H from scratch; each level equals the sum of its orders; every
    /// order is in the level of its locate, side and price; no empty level, no zero-share order; the counts agree.
    ///
    /// # Errors
    ///
    /// A sentence naming the first invariant that fails.
    pub fn check_invariants(&self) -> Result<(), String> {
        if self.h != self.state_hash_from_scratch() {
            return Err("H differs from H computed from the orders".into());
        }
        let mut rebuilt: HashMap<(u32, u32), Level> = HashMap::new();
        for order in self.orders.values() {
            if order.shares == 0 {
                return Err("an order has zero shares".into());
            }
            let level =
                rebuilt.entry((slot(order.locate, order.side), order.price)).or_insert(Level { shares: 0, orders: 0 });
            level.shares += u64::from(order.shares);
            level.orders += 1;
        }
        let mut levels = 0usize;
        for (&i, prices) in &self.levels {
            for (&price, level) in prices {
                levels += 1;
                if level.orders == 0 {
                    return Err("an empty level exists".into());
                }
                if rebuilt.get(&(i, price)) != Some(level) {
                    return Err(format!("level {price} of slot {i} differs from its orders"));
                }
            }
        }
        if levels != rebuilt.len() {
            return Err("an order is in no level".into());
        }
        Ok(())
    }
}
