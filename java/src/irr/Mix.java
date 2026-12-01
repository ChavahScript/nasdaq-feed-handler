package irr;

/** The mixing function and the contributions of SPEC 6. Every long is an unsigned 64-bit value. */
final class Mix {
  private Mix() {}

  static long mix64(long x) {
    long z1 = x + 0x9E3779B97F4A7C15L;
    long z2 = (z1 ^ (z1 >>> 30)) * 0xBF58476D1CE4E5B9L;
    long z3 = (z2 ^ (z2 >>> 27)) * 0x94D049BB133111EBL;
    return z3 ^ (z3 >>> 31);
  }

  /** Price and shares are 0 to 2^32 - 1, never sign-extended (SPEC 6.8). */
  static long order(long ref, long price, long shares, int locate, int side) {
    long w2 = (price << 32) | shares;
    long w3 = ((long) locate << 8) | side;
    return mix64(mix64(mix64(ref) ^ w2) ^ w3);
  }

  static long level(int locate, int side, long price, long shares, long orders) {
    long w4 = ((long) locate << 40) | ((long) side << 32) | price;
    return mix64(mix64(mix64(w4) ^ shares) ^ orders);
  }
}
