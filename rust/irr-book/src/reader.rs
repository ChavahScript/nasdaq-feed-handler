//! `BinaryFILE` reader (SPEC 3): a 2-byte big-endian length, then that many bytes, repeated.

use std::io::{self, Read};

/// How the input ended.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum End {
    /// Input ended exactly between records.
    Eof,
    /// A record of length zero.
    Marker,
    /// A record of length zero followed by more bytes.
    Trailing,
    /// Input ended inside a length or a message.
    Truncated,
}

/// Reads records from any byte source.
pub struct Reader<R: Read> {
    inner: R,
    end: Option<End>,
}

impl<R: Read> Reader<R> {
    /// Wraps a source; wrap it in a `BufReader` first if it is a file or a pipe.
    pub fn new(inner: R) -> Self {
        Reader { inner, end: None }
    }

    /// Why the last call returned `false`; `None` while records are still coming.
    #[must_use]
    pub fn end(&self) -> Option<End> {
        self.end
    }

    /// Reads up to `buf.len()` bytes, retrying interrupted reads; fewer only at the end of the input.
    fn fill(&mut self, buf: &mut [u8]) -> io::Result<usize> {
        let mut got = 0;
        while got < buf.len() {
            match self.inner.read(&mut buf[got..]) {
                Ok(0) => break,
                Ok(n) => got += n,
                Err(e) if e.kind() == io::ErrorKind::Interrupted => {}
                Err(e) => return Err(e),
            }
        }
        Ok(got)
    }

    /// Puts the next message into `msg`. Returns `false` at the end, after which [`Reader::end`] says why.
    ///
    /// # Errors
    ///
    /// Any read error of the source.
    pub fn next_message(&mut self, msg: &mut Vec<u8>) -> io::Result<bool> {
        if self.end.is_some() {
            return Ok(false);
        }
        let mut len = [0u8; 2];
        let got = self.fill(&mut len)?;
        if got < 2 {
            self.end = Some(if got == 0 { End::Eof } else { End::Truncated });
            return Ok(false);
        }
        let n = usize::from(u16::from_be_bytes(len));
        if n == 0 {
            let mut extra = [0u8; 1];
            self.end = Some(if self.fill(&mut extra)? == 0 { End::Marker } else { End::Trailing });
            return Ok(false);
        }
        msg.resize(n, 0);
        if self.fill(msg)? < n {
            self.end = Some(End::Truncated);
            return Ok(false);
        }
        Ok(true)
    }
}
