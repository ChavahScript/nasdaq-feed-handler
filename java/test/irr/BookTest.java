package irr;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertNull;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.Arrays;
import java.util.stream.Stream;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.Arguments;
import org.junit.jupiter.params.provider.MethodSource;

/** SPEC 6 and 7.3 to 7.5 with the cases of TESTING 5 and 6. */
final class BookTest {
  private static Book bookWith(long... refs) {
    Book book = new Book();
    for (long ref : refs) {
      assertEquals(Reject.NONE, book.apply(Wire.add(ref, 'B', 100, 100000, 7)));
    }
    return book;
  }

  /** The message is rejected for this reason, counted once, and changes nothing but K. */
  private static void expectReject(Book book, byte[] message, Reject reason) {
    long n = book.messages();
    long h = book.stateHash();
    long k = book.chain();
    long v = book.levelHash();
    int live = book.liveOrders();
    long[] before = Arrays.stream(Reject.values()).mapToLong(book::rejects).toArray();
    assertEquals(reason, book.apply(message));
    for (Reject r : Reject.values()) {
      assertEquals(before[r.ordinal()] + (r == reason ? 1 : 0), book.rejects(r), r.toString());
    }
    assertEquals(0, book.rejects(Reject.NONE));
    assertEquals(n + 1, book.messages());
    assertEquals(h, book.stateHash());
    assertEquals(Mix.mix64(k ^ h), book.chain());
    assertEquals(v, book.levelHash());
    assertEquals(live, book.liveOrders());
    assertTrue(book.checkInvariants());
  }

  @Test
  void emptyBook() {
    Book book = new Book();
    assertEquals(0, book.messages());
    assertEquals(0, book.stateHash());
    assertEquals(0, book.chain());
    assertEquals(0, book.levelHash());
    assertEquals(0, book.liveOrders());
    assertNull(book.best(0, 'B'));
    assertNull(book.best(65535, 'S'));
    assertTrue(book.checkInvariants());
  }

  @Test
  void goldenScript() {  // T3.20, T3.21
    Book book = new Book();
    int n = 0;
    for (G1.Row row : G1.ROWS) {
      String at = "message " + ++n;
      assertEquals(row.result(), book.apply(row.bytes()), at);
      assertEquals(n, book.messages(), at);
      assertEquals(row.live(), book.liveOrders(), at);
      assertEquals(row.bid7(), book.best(7, 'B'), at);
      assertEquals(row.ask7(), book.best(7, 'S'), at);
      assertEquals(row.h(), book.stateHash(), at);
      assertEquals(row.k(), book.chain(), at);
      assertEquals(row.v(), book.levelHash(), at);
      assertTrue(book.checkInvariants(), at);
      boolean otherLocateLive = n >= 6 && n < 19;
      assertEquals(otherLocateLive ? new Level(2000000000L, 2147483649L, 1) : null,
          book.best(65534, 'S'), at);
    }
  }

  @Test
  void unsignedTraps() {  // T3.19
    Book book = new Book();
    book.apply(G1.ROWS.get(5).bytes());
    assertEquals(0x4f127c5c4a5f341eL, book.stateHash());
    assertEquals(new Level(2000000000L, 2147483649L, 1), book.best(65534, 'S'));
    book.apply(G1.ROWS.get(18).bytes());
    assertEquals(0, book.stateHash());
    assertEquals(0, book.liveOrders());
  }

  @Test
  void allOnesAdd() {  // T3.25
    Book book = new Book();
    byte[] m = new byte[36];
    Arrays.fill(m, (byte) 0xff);
    m[0] = 'A';
    m[19] = 'B';
    Arrays.fill(m, 24, 32, (byte) 'Z');
    assertEquals(Reject.NONE, book.apply(m));
    assertEquals(0x64e803a8b032db75L, book.stateHash());
    assertEquals(1, book.liveOrders());
    assertEquals(new Level(4294967295L, 4294967295L, 1), book.best(65535, 'B'));
  }

  static Stream<Arguments> orderOfChecks() {  // T3.24
    return Stream.of(
        Arguments.of(Wire.cancel(5, 0, 7), new long[] {}, Reject.ZERO_SHARES),
        Arguments.of(Wire.executed(2, 10, 9), new long[] {1}, Reject.UNKNOWN_REF),
        Arguments.of(Wire.executed(1, 500, 9), new long[] {1}, Reject.LOCATE_MISMATCH),
        Arguments.of(Wire.replace(5, 6, 0, 100000, 7), new long[] {}, Reject.ZERO_SHARES),
        Arguments.of(Wire.replace(5, 1, 10, 100000, 7), new long[] {1}, Reject.UNKNOWN_REF),
        Arguments.of(Wire.replace(1, 2, 10, 100000, 9), new long[] {1, 2}, Reject.LOCATE_MISMATCH),
        Arguments.of(Wire.replace(1, 1, 10, 100000, 7), new long[] {1}, Reject.DUP_REF),
        Arguments.of(Wire.add(1, 'B', 0, 100000, 7), new long[] {1}, Reject.ZERO_SHARES),
        Arguments.of(Wire.delete(1, 9), new long[] {1}, Reject.LOCATE_MISMATCH),
        Arguments.of(Wire.add(1, 'b', 100, 100000, 7), new long[] {}, Reject.BAD_FIELD),
        Arguments.of(Arrays.copyOf(Wire.delete(1, 7), 18), new long[] {1}, Reject.BAD_LENGTH),
        // Further pairs in the order of SPEC 7.3.
        Arguments.of(Wire.executedWithPrice(5, 0, 7, (byte) 'n'), new long[] {}, Reject.BAD_FIELD),
        Arguments.of(Wire.add(1, 'x', 0, 100000, 7), new long[] {1}, Reject.BAD_FIELD),
        Arguments.of(Wire.delete(2, 9), new long[] {1}, Reject.UNKNOWN_REF),
        Arguments.of(Wire.replace(1, 2, 10, 100000, 7), new long[] {1, 2}, Reject.DUP_REF),
        Arguments.of(Wire.cancel(1, 101, 7), new long[] {1}, Reject.OVER_REDUCE),
        Arguments.of(Wire.executed(1, 4294967295L, 7), new long[] {1}, Reject.OVER_REDUCE));
  }

  @ParameterizedTest
  @MethodSource
  void orderOfChecks(byte[] message, long[] live, Reject expected) {
    expectReject(bookWith(live), message, expected);
  }

  static Stream<Arguments> eachReason() {  // T3.23
    return Stream.of(
        Arguments.of(new byte[0], Reject.EMPTY),
        Arguments.of(Wire.plain('S', 11), Reject.BAD_LENGTH),
        Arguments.of(Wire.executedWithPrice(1, 10, 7, (byte) 'y'), Reject.BAD_FIELD),
        Arguments.of(Wire.executed(1, 0, 7), Reject.ZERO_SHARES),
        Arguments.of(Wire.delete(2, 7), Reject.UNKNOWN_REF),
        Arguments.of(Wire.cancel(1, 10, 8), Reject.LOCATE_MISMATCH),
        Arguments.of(Wire.add(1, 'S', 10, 100000, 7), Reject.DUP_REF),
        Arguments.of(Wire.executedWithPrice(1, 101, 7, (byte) 'N'), Reject.OVER_REDUCE));
  }

  @ParameterizedTest
  @MethodSource
  void eachReason(byte[] message, Reject expected) {
    expectReject(bookWith(1), message, expected);
  }

  @Test
  void everyLengthOffByOneIsBad() {  // SPEC 4.3, 5.2
    for (int i = 0; i < Wire.LENGTHS.length; i++) {
      char type = Wire.TYPES.charAt(i);
      Book book = new Book();
      expectReject(book, Wire.plain(type, Wire.LENGTHS[i] - 1), Reject.BAD_LENGTH);
      expectReject(book, Wire.plain(type, Wire.LENGTHS[i] + 1), Reject.BAD_LENGTH);
      expectReject(book, Wire.plain(type, 1), Reject.BAD_LENGTH);
      assertEquals(3, book.count(type));  // a known type is counted even when rejected
      assertEquals(0, book.unknownTypes());
    }
  }

  @Test
  void typesThatDoNotTouchTheBook() {
    for (int i = 0; i < Wire.LENGTHS.length; i++) {
      char type = Wire.TYPES.charAt(i);
      if ("AFECXDU".indexOf(type) >= 0) {
        continue;
      }
      Book book = bookWith(1);
      long h = book.stateHash();
      long v = book.levelHash();
      long k = book.chain();
      assertEquals(Reject.NONE, book.apply(Wire.plain(type, Wire.LENGTHS[i])));
      assertEquals(1, book.count(type));
      assertEquals(h, book.stateHash());
      assertEquals(v, book.levelHash());
      assertEquals(Mix.mix64(k ^ h), book.chain());
    }
  }

  @Test
  void unknownTypesAreCountedAndNotRejected() {
    for (int type = 0; type < 256; type++) {
      if (Wire.TYPES.indexOf(type) >= 0) {
        continue;
      }
      for (int length : new int[] {1, 12, 36}) {
        Book book = bookWith(1);
        long h = book.stateHash();
        long k = book.chain();
        assertEquals(Reject.NONE, book.apply(Wire.plain((char) type, length)));
        assertEquals(1, book.unknownTypes());
        assertEquals(0, book.count(type));
        assertEquals(2, book.messages());
        assertEquals(h, book.stateHash());
        assertEquals(Mix.mix64(k ^ h), book.chain());
        for (Reject r : Reject.values()) {
          assertEquals(0, book.rejects(r));
        }
      }
    }
  }

  @Test
  void badSideAndPrintableBytes() {
    for (int b = 0; b < 256; b++) {
      for (char type : new char[] {'A', 'F'}) {
        Reject expected = b == 'B' || b == 'S' ? Reject.NONE : Reject.BAD_FIELD;
        assertEquals(expected, new Book().apply(Wire.add(type, 1, (byte) b, 10, 5, 7)));
      }
      Reject expected = b == 'Y' || b == 'N' ? Reject.NONE : Reject.BAD_FIELD;
      assertEquals(expected, bookWith(1).apply(Wire.executedWithPrice(1, 10, 7, (byte) b)));
    }
    // The side of P is not checked (SPEC 5.2).
    assertEquals(Reject.NONE, new Book().apply(Wire.plain('P', 44)));
  }

  @Test
  void executionOfTheLastShareMovesTheBest() {
    Book book = new Book();
    book.apply(Wire.add(1, 'S', 10, 200, 7));
    book.apply(Wire.add(2, 'S', 20, 210, 7));
    book.apply(Wire.add(3, 'B', 30, 190, 7));
    book.apply(Wire.add(4, 'B', 40, 180, 7));
    assertEquals(new Level(200, 10, 1), book.best(7, 'S'));
    assertEquals(new Level(190, 30, 1), book.best(7, 'B'));
    book.apply(Wire.executed(1, 10, 7));
    book.apply(Wire.executedWithPrice(3, 30, 7, (byte) 'Y'));
    assertEquals(new Level(210, 20, 1), book.best(7, 'S'));
    assertEquals(new Level(180, 40, 1), book.best(7, 'B'));
    assertEquals(2, book.liveOrders());
  }

  @Test
  void bestUsesUnsignedPrices() {
    Book book = new Book();
    book.apply(Wire.add(1, 'S', 10, 5, 7));
    book.apply(Wire.add(2, 'S', 10, 4294967295L, 7));
    book.apply(Wire.add(3, 'B', 10, 5, 7));
    book.apply(Wire.add(4, 'B', 10, 4294967295L, 7));
    assertEquals(5, book.best(7, 'S').price());
    assertEquals(4294967295L, book.best(7, 'B').price());
  }

  @Test
  void levelTotalsGoPast32Bits() {
    Book book = new Book();
    for (int i = 0; i < 5; i++) {
      book.apply(Wire.add(i, 'B', 4294967295L, 100, 65535));
    }
    assertEquals(new Level(100, 5 * 4294967295L, 5), book.best(65535, 'B'));
    assertEquals(Mix.level(65535, 'B', 100, 5 * 4294967295L, 5), book.levelHash());
  }

  @Test
  void replaceKeepsSideAndLocate() {
    Book book = new Book();
    book.apply(Wire.add(1, 'S', 10, 200, 7));
    assertEquals(Reject.NONE, book.apply(Wire.replace(1, 3, 25, 200, 7)));
    assertEquals(new Level(200, 25, 1), book.best(7, 'S'));
    assertEquals(Mix.order(3, 200, 25, 7, 'S'), book.stateHash());
    assertEquals(Reject.UNKNOWN_REF, book.apply(Wire.delete(1, 7)));
    assertEquals(Reject.NONE, book.apply(Wire.add(1, 'S', 1, 201, 7)));  // reference free again
  }
}
