//! `hashcmp A B`: compares two hash logs (SPEC 6.7) record by record.
//!
//! Prints `compared=N mismatches=M first_mismatch=I` (message number, 1-based, or `none`) and `lengths=equal` or
//! `lengths=differ`. Exit code 0 when the logs are identical, 2 when not, 1 on a read error or bad usage.

use std::fs::File;
use std::io::{self, BufReader, Read};
use std::process::ExitCode;

fn fill(r: &mut impl Read, buf: &mut [u8]) -> io::Result<usize> {
    let mut got = 0;
    while got < buf.len() {
        match r.read(&mut buf[got..]) {
            Ok(0) => break,
            Ok(n) => got += n,
            Err(e) if e.kind() == io::ErrorKind::Interrupted => {}
            Err(e) => return Err(e),
        }
    }
    Ok(got)
}

fn compare(a: &str, b: &str) -> io::Result<(u64, u64, Option<u64>, bool)> {
    let mut fa = BufReader::new(File::open(a)?);
    let mut fb = BufReader::new(File::open(b)?);
    let (mut ba, mut bb) = (vec![0u8; 1 << 20], vec![0u8; 1 << 20]);
    let (mut compared, mut mismatches, mut first) = (0u64, 0u64, None);
    loop {
        let (na, nb) = (fill(&mut fa, &mut ba)?, fill(&mut fb, &mut bb)?);
        let n = na.min(nb) / 8 * 8;
        for (i, (x, y)) in ba[..n].as_chunks::<8>().0.iter().zip(bb[..n].as_chunks::<8>().0).enumerate() {
            if x != y {
                mismatches += 1;
                first.get_or_insert(compared + i as u64 + 1);
            }
        }
        compared += (n / 8) as u64;
        if na != nb || na < ba.len() {
            // A log is whole 8-byte records; a leftover piece counts as a difference in length.
            return Ok((compared, mismatches, first, na == nb && na % 8 == 0));
        }
    }
}

fn main() -> ExitCode {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let [a, b] = args.as_slice() else {
        eprintln!("usage: hashcmp A B");
        return ExitCode::from(1);
    };
    match compare(a, b) {
        Ok((compared, mismatches, first, equal_length)) => {
            let first = first.map_or_else(|| "none".to_string(), |n| n.to_string());
            let lengths = if equal_length { "equal" } else { "differ" };
            println!("compared={compared} mismatches={mismatches} first_mismatch={first} lengths={lengths}");
            ExitCode::from(if mismatches == 0 && equal_length { 0 } else { 2 })
        }
        Err(e) => {
            eprintln!("hashcmp: {e}");
            ExitCode::from(1)
        }
    }
}
