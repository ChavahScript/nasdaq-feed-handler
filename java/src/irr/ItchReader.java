package irr;

import java.io.BufferedInputStream;
import java.io.IOException;
import java.io.InputStream;

/** Length-prefixed records of SPEC 3. */
final class ItchReader {
  enum End { NONE, EOF, MARKER, TRUNCATED, TRAILING }

  private final InputStream in;
  private End end = End.NONE;

  ItchReader(InputStream in) {
    this.in = new BufferedInputStream(in, 1 << 16);
  }

  End end() {
    return end;
  }

  /** The next message, or null when there is none; end() then says why. */
  byte[] next() throws IOException {
    if (end != End.NONE) {
      return null;
    }
    int high = in.read();
    if (high < 0) {
      return stop(End.EOF);
    }
    int low = in.read();
    if (low < 0) {
      return stop(End.TRUNCATED);
    }
    int length = high << 8 | low;
    if (length == 0) {
      return stop(in.read() < 0 ? End.MARKER : End.TRAILING);
    }
    byte[] message = new byte[length];
    return in.readNBytes(message, 0, length) == length ? message : stop(End.TRUNCATED);
  }

  private byte[] stop(End reason) {
    end = reason;
    return null;
  }
}
