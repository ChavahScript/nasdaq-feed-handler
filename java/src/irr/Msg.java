package irr;

import java.nio.ByteBuffer;

/** One message, reduced to what the book needs (SPEC 4.3, 4.4, 5.2). */
sealed interface Msg {
  record Add(long ref, char side, long shares, long price, int locate) implements Msg {}

  /** E, C and X take shares from an order in the same way. */
  record Reduce(long ref, long shares, int locate) implements Msg {}

  record Delete(long ref, int locate) implements Msg {}

  record Replace(long oldRef, long newRef, long shares, long price, int locate) implements Msg {}

  /** A valid message that does not change the book. */
  record Passive() implements Msg {}

  record Unknown() implements Msg {}

  record Bad(Reject reason) implements Msg {}

  Msg PASSIVE = new Passive();
  Msg UNKNOWN = new Unknown();
  Msg EMPTY = new Bad(Reject.EMPTY);
  Msg BAD_LENGTH = new Bad(Reject.BAD_LENGTH);
  Msg BAD_FIELD = new Bad(Reject.BAD_FIELD);

  /** Length of a message of this type, 0 for an unknown type. */
  static int length(int type) {
    return switch (type) {
      case 'S', 'W' -> 12;
      case 'D', 'B' -> 19;
      case 'Y', 'N' -> 20;
      case 'h' -> 21;
      case 'X' -> 23;
      case 'H' -> 25;
      case 'L' -> 26;
      case 'K' -> 28;
      case 'E' -> 31;
      case 'V', 'J', 'U' -> 35;
      case 'A', 'C' -> 36;
      case 'R' -> 39;
      case 'F', 'Q' -> 40;
      case 'P' -> 44;
      case 'O' -> 48;
      case 'I' -> 50;
      default -> 0;
    };
  }

  static Msg parse(byte[] m) {
    if (m.length == 0) {
      return EMPTY;
    }
    int type = m[0] & 0xFF;
    int length = length(type);
    if (length == 0) {
      return UNKNOWN;
    }
    if (m.length != length) {
      return BAD_LENGTH;
    }
    ByteBuffer b = ByteBuffer.wrap(m);  // big-endian by default
    int locate = Short.toUnsignedInt(b.getShort(1));
    return switch (type) {
      case 'A', 'F' -> m[19] == 'B' || m[19] == 'S'
          ? new Add(b.getLong(11), (char) m[19], u32(b, 20), u32(b, 32), locate)
          : BAD_FIELD;
      case 'C' -> m[31] == 'Y' || m[31] == 'N'
          ? new Reduce(b.getLong(11), u32(b, 19), locate)
          : BAD_FIELD;
      case 'E', 'X' -> new Reduce(b.getLong(11), u32(b, 19), locate);
      case 'D' -> new Delete(b.getLong(11), locate);
      case 'U' -> new Replace(b.getLong(11), b.getLong(19), u32(b, 27), u32(b, 31), locate);
      default -> PASSIVE;
    };
  }

  private static long u32(ByteBuffer b, int offset) {
    return Integer.toUnsignedLong(b.getInt(offset));
  }
}
