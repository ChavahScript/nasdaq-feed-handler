package irr;

import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNull;

import irr.ItchReader.End;
import java.io.ByteArrayInputStream;
import java.io.FilterInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.Arrays;
import org.junit.jupiter.api.Test;

/** SPEC 3. */
final class ItchReaderTest {
  private static final byte[] M1 = Wire.delete(1, 7);
  private static final byte[] M2 = Wire.plain('S', 12);

  private static void expect(InputStream in, End end, byte[]... messages) throws IOException {
    ItchReader reader = new ItchReader(in);
    for (byte[] m : messages) {
      assertEquals(End.NONE, reader.end());
      assertArrayEquals(m, reader.next());
    }
    assertNull(reader.next());
    assertEquals(end, reader.end());
    assertNull(reader.next());
    assertEquals(end, reader.end());
  }

  private static void expect(byte[] in, End end, byte[]... messages) throws IOException {
    expect(new ByteArrayInputStream(in), end, messages);
    expect(new OneByteStream(in), end, messages);
  }

  /** A pipe may hand over fewer bytes than asked for. */
  private static final class OneByteStream extends FilterInputStream {
    OneByteStream(byte[] data) {
      super(new ByteArrayInputStream(data));
    }

    @Override
    public int read(byte[] b, int off, int len) throws IOException {
      return super.read(b, off, Math.min(len, 1));
    }

    @Override
    public int available() {
      return 0;  // or a buffer in front of this stream would keep asking until it has everything
    }
  }

  @Test
  void emptyInput() throws IOException {
    expect(new byte[0], End.EOF);
  }

  @Test
  void endsBetweenRecords() throws IOException {
    expect(Wire.records(M1, M2), End.EOF, M1, M2);
  }

  @Test
  void endRecord() throws IOException {
    expect(Wire.concat(Wire.records(M1, M2), 0, 0), End.MARKER, M1, M2);
    expect(new byte[] {0, 0}, End.MARKER);
  }

  @Test
  void bytesAfterTheEndRecord() throws IOException {
    expect(Wire.concat(Wire.records(M1), 0, 0, 0), End.TRAILING, M1);
    expect(Wire.concat(Wire.records(M1), 0, 0, 255), End.TRAILING, M1);
  }

  @Test
  void everyCutOfTwoRecords() throws IOException {
    byte[] all = Wire.records(M1, M2);
    int first = 2 + M1.length;
    for (int n = 0; n < all.length; n++) {
      byte[] cut = Arrays.copyOf(all, n);
      byte[][] whole = n >= first ? new byte[][] {M1} : new byte[0][];
      expect(cut, n == 0 || n == first ? End.EOF : End.TRUNCATED, whole);
    }
  }

  @Test
  void lengthIsUnsignedAndHasNoMaximum() throws IOException {
    for (int n : new int[] {128, 255, 256, 32767, 32768, 65535}) {
      byte[] m = new byte[n];
      Arrays.fill(m, (byte) 0xff);
      expect(Wire.records(m, M1), End.EOF, m, M1);
    }
  }
}
