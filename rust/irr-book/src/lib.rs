//! Command line of the Rust book (SPEC 8 and 15): reads `BinaryFILE` records, applies them, writes the lines of
//! SPEC 7.7 and, on request, the hash log of SPEC 6.7.

pub mod reader;

use std::fmt::Write as _;
use std::fs::File;
use std::io::{self, BufWriter, Read, Write};

use irr_core::{Book, Reject};
use reader::{End, Reader};

const USAGE: &str = "usage: irr_book_rs [--hashlog FILE] [--limit N] [--checkpoint N] [--check-every N] < records";

/// Parsed command line.
#[derive(Debug, PartialEq, Eq)]
struct Options {
    hashlog: Option<String>,
    limit: Option<u64>,
    checkpoint: u64,
    check_every: Option<u64>,
}

/// SPEC 15: one or more ASCII digits, at most 2^63 - 1.
fn number(text: &str) -> Option<u64> {
    if text.is_empty() || !text.bytes().all(|b| b.is_ascii_digit()) {
        return None;
    }
    text.parse::<u64>().ok().filter(|n| i64::try_from(*n).is_ok())
}

fn parse_args(args: &[String]) -> Result<Options, String> {
    let mut opts = Options { hashlog: None, limit: None, checkpoint: 1_000_000, check_every: None };
    let mut it = args.iter();
    while let Some(flag) = it.next() {
        let value = it.next().ok_or_else(|| format!("{flag} needs a value"))?;
        let count =
            |min: u64| number(value).filter(|n| *n >= min).ok_or_else(|| format!("{flag}: bad number {value:?}"));
        match flag.as_str() {
            "--hashlog" => opts.hashlog = Some(value.clone()),
            "--limit" => opts.limit = Some(count(0)?),
            "--checkpoint" => opts.checkpoint = count(1)?,
            "--check-every" => opts.check_every = Some(count(1)?),
            _ => return Err(format!("unknown argument {flag}")),
        }
    }
    Ok(opts)
}

fn state_line(book: &Book) -> String {
    format!(
        "live={} H={:016x} K={:016x} V={:016x}",
        book.live_orders(),
        book.state_hash(),
        book.chain(),
        book.level_hash()
    )
}

/// Runs the program on `input`. Returns the exit code of SPEC 15 (0, 1, 2, 3 or 4).
///
/// # Errors
///
/// An I/O error on the output streams; read errors and bad usage are reported on `err` and become exit code 1.
pub fn run(args: &[String], input: impl Read, out: &mut impl Write, err: &mut impl Write) -> io::Result<i32> {
    let opts = match parse_args(args) {
        Ok(o) => o,
        Err(message) => {
            writeln!(err, "irr_book_rs: {message}\n{USAGE}")?;
            return Ok(1);
        }
    };
    let mut hashlog = match &opts.hashlog {
        None => None,
        Some(path) => match File::create(path) {
            Ok(f) => Some(BufWriter::with_capacity(1 << 20, f)),
            Err(e) => {
                writeln!(err, "irr_book_rs: cannot write {path}: {e}")?;
                return Ok(1);
            }
        },
    };

    let mut reader = Reader::new(input);
    let mut book = Book::new();
    let mut msg = Vec::with_capacity(1 << 16);
    let mut limit_hit = opts.limit == Some(0);
    while !limit_hit {
        match reader.next_message(&mut msg) {
            Ok(true) => {}
            Ok(false) => break,
            Err(e) => {
                writeln!(out, "end=error")?;
                writeln!(err, "irr_book_rs: read error: {e}")?;
                return Ok(1);
            }
        }
        let _ = book.apply(&msg);
        let n = book.messages();
        if let Some(log) = hashlog.as_mut() {
            log.write_all(&book.state_hash().to_be_bytes())?;
        }
        if n.is_multiple_of(opts.checkpoint) {
            writeln!(out, "checkpoint n={n} {}", state_line(&book))?;
        }
        if let Some(every) = opts.check_every
            && n.is_multiple_of(every)
            && let Err(why) = book.check_invariants()
        {
            writeln!(err, "irr_book_rs: invariant broken after message {n}: {why}")?;
            return Ok(1);
        }
        limit_hit = opts.limit == Some(n);
    }
    if let Some(mut log) = hashlog {
        log.flush()?;
    }

    let end = if limit_hit {
        "limit"
    } else {
        match reader.end() {
            Some(End::Eof) | None => "eof",
            Some(End::Marker | End::Trailing) => "marker",
            Some(End::Truncated) => "truncated",
        }
    };
    writeln!(out, "end={end}")?;
    writeln!(out, "messages={} unknown_types={} {}", book.messages(), book.unknown_types(), state_line(&book))?;
    let mut line = String::from("rejects");
    for reason in Reject::ALL {
        let _ = write!(line, " {}={}", reason.name(), book.rejects(reason));
    }
    writeln!(out, "{line}")?;
    let mut line = String::from("types");
    for kind in 0..=255u8 {
        let count = book.count(kind);
        if count > 0 {
            let _ = write!(line, " {}={count}", char::from(kind));
        }
    }
    writeln!(out, "{line}")?;

    let rejected = Reject::ALL.iter().any(|r| book.rejects(*r) > 0);
    let code = match (limit_hit, reader.end()) {
        (false, Some(End::Trailing)) => {
            writeln!(err, "irr_book_rs: bytes after the end record")?;
            3
        }
        (false, Some(End::Truncated)) => {
            writeln!(err, "irr_book_rs: input ends inside a record")?;
            4
        }
        _ if rejected => 2,
        _ => 0,
    };
    Ok(code)
}
