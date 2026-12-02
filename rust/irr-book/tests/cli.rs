//! The program end to end on constructed inputs: the lines of SPEC 7.7, exit codes of SPEC 15, the hash log of
//! SPEC 6.7 and the `BinaryFILE` cases of TESTING T3.16. Expected text and values come from the documents.

#[path = "../../irr-core/tests/data/g1_data.rs"]
// The hash values are written as in TESTING.md, without separators, so they can be searched for there.
#[allow(clippy::unreadable_literal)]
mod g1_data;

use std::fs;
use std::process::Command;

use g1_data::{G1, G1_STATE};

fn hex(s: &str) -> Vec<u8> {
    (0..s.len()).step_by(2).map(|i| u8::from_str_radix(&s[i..i + 2], 16).unwrap()).collect()
}

/// `BinaryFILE` of the first `n` messages of G1, optionally with the empty end record.
fn file(n: usize, end_record: bool) -> Vec<u8> {
    let mut f = Vec::new();
    for m in &G1[..n] {
        let m = hex(m);
        f.extend_from_slice(&u16::try_from(m.len()).unwrap().to_be_bytes());
        f.extend_from_slice(&m);
    }
    if end_record {
        f.extend_from_slice(&[0, 0]);
    }
    f
}

fn go(args: &[&str], input: &[u8]) -> (i32, String, String) {
    let args: Vec<String> = args.iter().map(|s| (*s).to_string()).collect();
    let (mut out, mut err) = (Vec::new(), Vec::new());
    let code = irr_book::run(&args, input, &mut out, &mut err).unwrap();
    (code, String::from_utf8(out).unwrap(), String::from_utf8(err).unwrap())
}

#[test]
fn g1_prints_the_lines_of_spec_7_7() {
    // SPEC 7.7, "the expected lines for G1"; the file has no end record.
    let (code, out, _) = go(&[], &file(22, false));
    assert_eq!(
        out,
        "end=eof\n\
         messages=22 unknown_types=0 live=0 H=0000000000000000 K=77c5a3f33ae52da9 V=0000000000000000\n\
         rejects empty=0 bad_length=0 bad_field=0 zero_shares=1 unknown_ref=1 locate_mismatch=1 dup_ref=2 over_reduce=1\n\
         types A=5 C=1 D=4 E=3 F=1 P=1 R=1 S=2 U=2 X=2\n"
    );
    assert_eq!(code, 2, "G1 has rejects");
}

#[test]
fn g1_with_end_record_ends_with_marker() {
    let (code, out, _) = go(&[], &file(22, true));
    assert!(out.starts_with("end=marker\n"));
    assert_eq!(code, 2);
}

#[test]
fn limit_and_checkpoint_lines() {
    // T3.17: --limit 10 --checkpoint 5: checkpoint lines at 5 and 10 with H, K and V of TESTING 5.2 and 5.3.
    let (code, out, _) = go(&["--limit", "10", "--checkpoint", "5"], &file(22, false));
    let line = |n: usize| {
        let (_, live, _, _, h, k, v) = G1_STATE[n - 1];
        format!("checkpoint n={n} live={live} H={h:016x} K={k:016x} V={v:016x}\n")
    };
    assert!(out.starts_with(&format!("{}{}end=limit\nmessages=10 ", line(5), line(10))), "{out}");
    assert_eq!(code, 0);

    let (_, out, _) = go(&["--limit", "0"], &file(22, false));
    assert!(out.starts_with("end=limit\nmessages=0 unknown_types=0 live=0 H=0000000000000000 K=0000000000000000"));

    // An input of exactly N messages with --limit N also ends with end=limit.
    let (_, out, _) = go(&["--limit", "22"], &file(22, false));
    assert!(out.starts_with("end=limit\nmessages=22 "));
}

#[test]
fn binary_file_endings() {
    // T3.16 on a script without rejects: the two System Events of G1 (messages 1 and 22).
    let two: Vec<u8> = [1usize, 22]
        .iter()
        .flat_map(|&n| {
            let m = hex(G1[n - 1]);
            let mut r = u16::try_from(m.len()).unwrap().to_be_bytes().to_vec();
            r.extend(m);
            r
        })
        .collect();
    let with = |extra: &[u8]| [two.as_slice(), extra].concat();

    let cases: [(&str, Vec<u8>, &str, i32); 5] = [
        ("no end record", with(&[]), "end=eof", 0),
        ("empty end record", with(&[0, 0]), "end=marker", 0),
        ("cut inside a length", with(&[0]), "end=truncated", 4),
        ("cut inside a message", with(&[0, 12, 0x53, 0]), "end=truncated", 4),
        ("byte after the end record", with(&[0, 0, 7]), "end=marker", 3),
    ];
    for (name, bytes, first_line, exit) in cases {
        let (code, out, err) = go(&[], &bytes);
        assert_eq!(out.lines().next(), Some(first_line), "{name}");
        assert!(out.contains("messages=2 "), "{name}: the two whole messages are applied");
        assert_eq!(code, exit, "{name}");
        assert_eq!(err.is_empty(), exit == 0, "{name}: the error goes to standard error");
    }
}

#[test]
fn hash_log_is_one_big_endian_h_per_message() {
    let path = format!("{}/g1.hashlog", env!("CARGO_TARGET_TMPDIR"));
    let (code, _, _) = go(&["--hashlog", &path, "--check-every", "1"], &file(22, false));
    assert_eq!(code, 2);
    let log = fs::read(&path).unwrap();
    assert_eq!(log.len(), 22 * 8, "TESTING 5.4: 176 bytes");
    let want: Vec<u8> = G1_STATE.iter().flat_map(|row| row.4.to_be_bytes()).collect();
    assert_eq!(log, want);
}

#[test]
fn bad_usage_is_exit_1() {
    let bad: [&[&str]; 11] = [
        &["--limit"],
        &["--limit", "-1"],
        &["--limit", "+5"],
        &["--limit", ""],
        &["--limit", "9223372036854775808"],
        &["--limit", "99999999999999999999999"],
        &["--checkpoint", "0"],
        &["--check-every", "0"],
        &["--bogus", "1"],
        &["--hashlog", "/nonexistent-dir/x.hashlog"],
        &["positional"],
    ];
    for args in bad {
        let (code, out, err) = go(args, &file(22, false));
        assert_eq!(code, 1, "{args:?}");
        assert!(out.is_empty() && !err.is_empty(), "{args:?}");
    }
    // The largest accepted number.
    assert_eq!(go(&["--limit", "9223372036854775807"], &file(3, false)).0, 0);
    assert_eq!(go(&["--limit", "0"], &file(3, false)).0, 0);
}

fn hashcmp(a: &[u8], b: &[u8], name: &str) -> (i32, String) {
    let dir = env!("CARGO_TARGET_TMPDIR");
    let (pa, pb) = (format!("{dir}/{name}-a"), format!("{dir}/{name}-b"));
    fs::write(&pa, a).unwrap();
    fs::write(&pb, b).unwrap();
    let out = Command::new(env!("CARGO_BIN_EXE_hashcmp")).args([&pa, &pb]).output().unwrap();
    (out.status.code().unwrap(), String::from_utf8(out.stdout).unwrap())
}

#[test]
fn hashcmp_reports_the_first_difference() {
    let a: Vec<u8> = (0..40u8).collect();
    assert_eq!(hashcmp(&a, &a, "same"), (0, "compared=5 mismatches=0 first_mismatch=none lengths=equal\n".into()));
    let mut b = a.clone();
    b[8 * 3 + 5] ^= 1; // record 4
    b[8 * 4] ^= 1; // record 5
    assert_eq!(hashcmp(&a, &b, "diff"), (2, "compared=5 mismatches=2 first_mismatch=4 lengths=equal\n".into()));
    assert_eq!(
        hashcmp(&a, &a[..32], "short"),
        (2, "compared=4 mismatches=0 first_mismatch=none lengths=differ\n".into())
    );
}
