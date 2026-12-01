package irr;

import java.io.ByteArrayOutputStream;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;

/** Encodes messages from the field tables of SPEC 4.4 and records from SPEC 3. */
final class Wire {
  /** Every type of SPEC 4.3 with its length. */
  static final String TYPES = "SRHYLVWKJhAFECXDUPQBINO";
  static final int[] LENGTHS = {
    12, 39, 25, 20, 26, 35, 12, 28, 35, 21, 36, 40, 31, 36, 23, 19, 35, 44, 40, 19, 50, 20, 48
  };

  private Wire() {}

  private static ByteBuffer start(char type, int length, int locate) {
    ByteBuffer b = ByteBuffer.allocate(length);
    b.put((byte) type).putShort((short) locate).putShort((short) 0);
    return b.putShort((short) 0x1f1a).putInt(0xced9f000);
  }

  /** A message of a type whose fields do not matter here: the header, then spaces. */
  static byte[] plain(char type, int length) {
    ByteBuffer b = ByteBuffer.allocate(length);
    for (int i = 0; i < length; i++) {
      b.put((byte) (i == 0 ? type : i < 11 ? i : ' '));
    }
    return b.array();
  }

  static byte[] add(long ref, char side, long shares, long price, int locate) {
    return add('A', ref, (byte) side, shares, price, locate);
  }

  static byte[] add(char type, long ref, byte side, long shares, long price, int locate) {
    ByteBuffer b = start(type, type == 'F' ? 40 : 36, locate);
    b.putLong(ref).put(side).putInt((int) shares).put("IRRA    ".getBytes(StandardCharsets.US_ASCII));
    b.putInt((int) price);
    if (type == 'F') {
      b.put("TEST".getBytes(StandardCharsets.US_ASCII));
    }
    return b.array();
  }

  static byte[] executed(long ref, long shares, int locate) {
    return start('E', 31, locate).putLong(ref).putInt((int) shares).putLong(77).array();
  }

  static byte[] executedWithPrice(long ref, long shares, int locate, byte printable) {
    ByteBuffer b = start('C', 36, locate).putLong(ref).putInt((int) shares).putLong(77);
    return b.put(printable).putInt(123456).array();
  }

  static byte[] cancel(long ref, long shares, int locate) {
    return start('X', 23, locate).putLong(ref).putInt((int) shares).array();
  }

  static byte[] delete(long ref, int locate) {
    return start('D', 19, locate).putLong(ref).array();
  }

  static byte[] replace(long oldRef, long newRef, long shares, long price, int locate) {
    ByteBuffer b = start('U', 35, locate).putLong(oldRef).putLong(newRef);
    return b.putInt((int) shares).putInt((int) price).array();
  }

  /** BinaryFILE records without an end record. */
  static byte[] records(byte[]... messages) {
    ByteArrayOutputStream out = new ByteArrayOutputStream();
    for (byte[] m : messages) {
      out.write(m.length >>> 8);
      out.write(m.length);
      out.writeBytes(m);
    }
    return out.toByteArray();
  }

  static byte[] concat(byte[] a, int... more) {
    byte[] r = java.util.Arrays.copyOf(a, a.length + more.length);
    for (int i = 0; i < more.length; i++) {
      r[a.length + i] = (byte) more[i];
    }
    return r;
  }
}
