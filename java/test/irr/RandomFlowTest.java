package irr;

import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.Random;
import org.junit.jupiter.api.Test;

/**
 * Random flows against a model that keeps nothing but a list of orders and computes H, V and the
 * best levels from scratch. It is written from SPEC 6 and 7.3 and shares only Mix with the book.
 */
final class RandomFlowTest {
  private record Ord(long ref, char side, long shares, long price, int locate) {}

  private static final class Model {
    final List<Ord> orders = new ArrayList<>();
    long k;

    int find(long ref) {
      for (int i = 0; i < orders.size(); i++) {
        if (orders.get(i).ref == ref) {
          return i;
        }
      }
      return -1;
    }

    Reject add(Ord o) {
      if (o.shares == 0) {
        return Reject.ZERO_SHARES;
      }
      if (find(o.ref) >= 0) {
        return Reject.DUP_REF;
      }
      orders.add(o);
      return Reject.NONE;
    }

    Reject reduce(long ref, long shares, int locate) {
      if (shares == 0) {
        return Reject.ZERO_SHARES;
      }
      int i = find(ref);
      if (i < 0) {
        return Reject.UNKNOWN_REF;
      }
      Ord o = orders.get(i);
      if (o.locate != locate) {
        return Reject.LOCATE_MISMATCH;
      }
      if (shares > o.shares) {
        return Reject.OVER_REDUCE;
      }
      orders.remove(i);
      if (shares < o.shares) {
        orders.add(new Ord(ref, o.side, o.shares - shares, o.price, locate));
      }
      return Reject.NONE;
    }

    Reject delete(long ref, int locate) {
      int i = find(ref);
      if (i < 0) {
        return Reject.UNKNOWN_REF;
      }
      if (orders.get(i).locate != locate) {
        return Reject.LOCATE_MISMATCH;
      }
      orders.remove(i);
      return Reject.NONE;
    }

    Reject replace(long oldRef, long newRef, long shares, long price, int locate) {
      if (shares == 0) {
        return Reject.ZERO_SHARES;
      }
      int i = find(oldRef);
      if (i < 0) {
        return Reject.UNKNOWN_REF;
      }
      Ord o = orders.get(i);
      if (o.locate != locate) {
        return Reject.LOCATE_MISMATCH;
      }
      if (find(newRef) >= 0) {
        return Reject.DUP_REF;
      }
      orders.remove(i);
      orders.add(new Ord(newRef, o.side, shares, price, locate));
      return Reject.NONE;
    }

    long h() {
      long h = 0;
      for (Ord o : orders) {
        h += Mix.order(o.ref, o.price, o.shares, o.locate, o.side);
      }
      return h;
    }

    Level level(int locate, char side, long price) {
      long shares = 0;
      long count = 0;
      for (Ord o : orders) {
        if (o.locate == locate && o.side == side && o.price == price) {
          shares += o.shares;
          count++;
        }
      }
      return count == 0 ? null : new Level(price, shares, count);
    }
  }

  private static final int[] LOCATES = {1, 7, 65535};
  private static final long[] PRICES = {
    0, 1, 2, 99999, 100000, 100001, 2147483647L, 2147483648L, 2000000000L, 4294967295L
  };
  private static final char[] SIDES = {'B', 'S'};

  private final long[] refs = new long[40];
  private final boolean[] seen = new boolean[Reject.values().length];
  private Random random;
  private byte[] bytes;

  private Reject step(Model model) {
    long ref = refs[random.nextInt(refs.length)];
    long other = refs[random.nextInt(refs.length)];
    int locate = LOCATES[random.nextInt(LOCATES.length)];
    long price = PRICES[random.nextInt(PRICES.length)];
    long shares = random.nextInt(201);
    char side = SIDES[random.nextInt(2)];
    char type = "AFECXDU".charAt(random.nextInt(7));
    bytes = switch (type) {
      case 'A', 'F' -> Wire.add(type, ref, (byte) side, shares, price, locate);
      case 'E' -> Wire.executed(ref, shares, locate);
      case 'C' -> Wire.executedWithPrice(ref, shares, locate, (byte) "YN".charAt(random.nextInt(2)));
      case 'X' -> Wire.cancel(ref, shares, locate);
      case 'D' -> Wire.delete(ref, locate);
      default -> Wire.replace(ref, other, shares, price, locate);
    };
    int wild = random.nextInt(40);  // some messages are broken on the way
    if (wild == 0) {
      bytes = Arrays.copyOf(bytes, random.nextInt(bytes.length));
      return bytes.length == 0 ? Reject.EMPTY : Reject.BAD_LENGTH;
    } else if (wild == 1) {
      bytes = Wire.add("AF".charAt(random.nextInt(2)), ref, (byte) 'b', shares, price, locate);
      return Reject.BAD_FIELD;
    } else if (wild == 2) {
      int i = random.nextInt(Wire.LENGTHS.length);
      if ("AFECXDU".indexOf(Wire.TYPES.charAt(i)) < 0) {
        bytes = Wire.plain(Wire.TYPES.charAt(i), Wire.LENGTHS[i]);
        return Reject.NONE;
      }
      bytes[0] = (byte) 0xC1;
      return Reject.NONE;
    }
    return switch (type) {
      case 'A', 'F' -> model.add(new Ord(ref, side, shares, price, locate));
      case 'E', 'C', 'X' -> model.reduce(ref, shares, locate);
      case 'D' -> model.delete(ref, locate);
      default -> model.replace(ref, other, shares, price, locate);
    };
  }

  @Test
  void agreesWithTheModelAfterEveryMessage() {
    int rejected = 0;
    for (int seed = 1; seed <= 200; seed++) {
      random = new Random(seed);
      for (int i = 0; i < refs.length; i++) {
        refs[i] = random.nextBoolean() ? i : random.nextLong();
      }
      Book book = new Book();
      Model model = new Model();
      for (int n = 1; n <= 2000; n++) {
        Reject expected = step(model);
        seen[expected.ordinal()] = true;
        rejected += expected == Reject.NONE ? 0 : 1;
        long h = model.h();
        model.k = Mix.mix64(model.k ^ h);
        Reject actual = book.apply(bytes);
        if (actual != expected || book.stateHash() != h || book.chain() != model.k
            || book.liveOrders() != model.orders.size() || !book.checkInvariants()) {
          assertEquals(expected, actual, "seed " + seed + " message " + n);
          assertEquals(h, book.stateHash(), "H, seed " + seed + " message " + n);
          assertEquals(model.k, book.chain(), "K, seed " + seed + " message " + n);
          assertEquals(model.orders.size(), book.liveOrders());
          assertTrue(book.checkInvariants(), "invariants, seed " + seed + " message " + n);
        }
        if (n % 10 == 0) {
          checkLevels(book, model, "seed " + seed + " message " + n);
        }
      }
    }
    assertTrue(rejected > 100_000, "a large part is meant to be rejected: " + rejected);
    for (Reject r : Reject.values()) {
      assertTrue(seen[r.ordinal()], "no case of " + r);
    }
  }

  private static void checkLevels(Book book, Model model, String at) {
    long v = 0;
    for (int locate : LOCATES) {
      for (char side : SIDES) {
        Level best = null;
        for (long price : PRICES) {
          Level level = model.level(locate, side, price);
          if (level == null) {
            continue;
          }
          v += Mix.level(locate, side, price, level.shares(), level.orders());
          if (best == null || (side == 'B' ? price > best.price() : price < best.price())) {
            best = level;
          }
        }
        assertEquals(best, book.best(locate, side), at);
      }
    }
    assertEquals(v, book.levelHash(), at);
  }

  @Test
  void sameOrdersInAnyOrderGiveTheSameHashes() {  // T3.05 for this book
    List<byte[]> adds = new ArrayList<>();
    Random shuffle = new Random(5);
    for (int i = 0; i < 50; i++) {
      adds.add(Wire.add(shuffle.nextLong(), SIDES[i % 2], 1 + i, PRICES[i % 10], LOCATES[i % 3]));
    }
    Book first = new Book();
    adds.forEach(first::apply);
    for (int round = 0; round < 100; round++) {
      java.util.Collections.shuffle(adds, shuffle);
      Book book = new Book();
      adds.forEach(book::apply);
      assertEquals(50, book.liveOrders());
      assertEquals(first.stateHash(), book.stateHash());
      assertEquals(first.levelHash(), book.levelHash());
    }
  }

  /** Many references with equal low bits or equal high bits, inserted and removed. */
  @Test
  void manyReferences() {
    Book book = new Book();
    long h = 0;
    for (int i = 0; i < 100_000; i++) {
      long ref = i % 2 == 0 ? (long) i << 32 : 0xffff_ffff_0000_0000L + i;
      assertEquals(Reject.NONE, book.apply(Wire.add(ref, 'B', 1 + i, i % 100, i % 5)));
      h += Mix.order(ref, i % 100, 1 + i, i % 5, 'B');
    }
    assertEquals(h, book.stateHash());
    assertEquals(100_000, book.liveOrders());
    assertTrue(book.checkInvariants());
    for (int i = 99_999; i >= 0; i--) {
      long ref = i % 2 == 0 ? (long) i << 32 : 0xffff_ffff_0000_0000L + i;
      assertEquals(Reject.NONE, book.apply(Wire.delete(ref, i % 5)));
    }
    assertEquals(0, book.stateHash());
    assertEquals(0, book.levelHash());
    assertEquals(0, book.liveOrders());
    assertTrue(book.checkInvariants());
  }
}
