package irr;

import static org.junit.jupiter.api.Assertions.assertEquals;

import java.math.BigInteger;
import java.util.Random;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.CsvSource;

/** SPEC 6.1, 6.2 and 6.5. */
final class MixTest {
  private static final BigInteger MOD = BigInteger.ONE.shiftLeft(64);

  private static long hex(String s) {
    return Long.parseUnsignedLong(s, 16);
  }

  @ParameterizedTest(name = "T3.02 mix64({0})")
  @CsvSource({
    "0000000000000000, e220a8397b1dcdaf",
    "0000000000000001, 910a2dec89025cc1",
    "8000000000000000, 481ec0a212a9f3db",
    "ffffffffffffffff, e4d971771b652c20"
  })
  void mix64Vectors(String x, String expected) {
    assertEquals(hex(expected), Mix.mix64(hex(x)));
  }

  @ParameterizedTest(name = "T3.04 {0}")
  @CsvSource({
    "00000000000003e9, 100000, 500, 7, B, 25198a2c82ce2046",
    "00000000000003e9, 100000, 300, 7, B, 8db7a7f513c4d12f",
    "00000000000003e9, 100000, 500, 7, S, 2a3055e77a395bc3",
    "0000000000000000, 0, 0, 0, B, f90a6ba5e67f0787",
    "8000000000000001, 2000000000, 2147483649, 65534, S, 4f127c5c4a5f341e",
    "ffffffffffffffff, 4294967295, 4294967295, 65535, B, 64e803a8b032db75"
  })
  void orderContributions(
      String ref, long price, long shares, int locate, char side, String expected) {
    assertEquals(hex(expected), Mix.order(hex(ref), price, shares, locate, side));
  }

  /** V after G1 message 3 is one level, and V after message 6 adds the locate 65534 level. */
  @Test
  void levelContributionsFromG1() {
    assertEquals(0xdfbc62ccdb2cdf6bL, Mix.level(7, 'B', 100000, 500, 1));
    assertEquals(
        0x26d5f06ef678aaa6L - 0xdf8336e421abc7e6L,
        Mix.level(65534, 'S', 2000000000L, 2147483649L, 1));
  }

  /** The formulas again in unbounded integers, where no shift is signed and nothing wraps by itself. */
  @Test
  void agreesWithUnboundedIntegers() {
    Random random = new Random(1);
    for (int i = 0; i < 20_000; i++) {
      long ref = random.nextLong();
      long price = Integer.toUnsignedLong(random.nextInt());
      long shares = Integer.toUnsignedLong(random.nextInt());
      long total = random.nextLong();
      long orders = random.nextInt(1 << 20);
      int locate = random.nextInt(65536);
      char side = random.nextBoolean() ? 'B' : 'S';
      assertEquals(bigMix(unsigned(ref)).longValue(), Mix.mix64(ref));
      BigInteger w2 = big(price).shiftLeft(32).add(big(shares));
      BigInteger w3 = big(locate).shiftLeft(8).add(big(side));
      assertEquals(
          bigMix(bigMix(bigMix(unsigned(ref)).xor(w2)).xor(w3)).longValue(),
          Mix.order(ref, price, shares, locate, side));
      BigInteger w4 = big(locate).shiftLeft(40).add(big(side).shiftLeft(32)).add(big(price));
      assertEquals(
          bigMix(bigMix(bigMix(w4).xor(unsigned(total))).xor(big(orders))).longValue(),
          Mix.level(locate, side, price, total, orders));
    }
  }

  private static BigInteger big(long nonNegative) {
    return BigInteger.valueOf(nonNegative);
  }

  private static BigInteger unsigned(long x) {
    return new BigInteger(Long.toUnsignedString(x));
  }

  private static BigInteger bigMix(BigInteger x) {
    BigInteger z1 = x.add(new BigInteger("9E3779B97F4A7C15", 16)).mod(MOD);
    BigInteger z2 =
        z1.xor(z1.shiftRight(30)).multiply(new BigInteger("BF58476D1CE4E5B9", 16)).mod(MOD);
    BigInteger z3 =
        z2.xor(z2.shiftRight(27)).multiply(new BigInteger("94D049BB133111EB", 16)).mod(MOD);
    return z3.xor(z3.shiftRight(31));
  }
}
