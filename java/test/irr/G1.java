package irr;

import java.util.HexFormat;
import java.util.List;

/** The golden script of TESTING 5: bytes (5.1), state after each message (5.2) and V (5.3). */
final class G1 {
  record Row(String hex, Reject result, int live, Level bid7, Level ask7, long h, long k, long v) {
    byte[] bytes() {
      return HexFormat.of().parseHex(hex);
    }
  }

  static final List<Row> ROWS = List.of(
      new Row("530000000009d29229e0004f",
          Reject.NONE, 0, null, null,
          0x0000000000000000L, 0xe220a8397b1dcdafL, 0x0000000000000000L),
      new Row("520007000009d29229e3e849525241202020204e20000000644e435a20504e20314e000000004e",
          Reject.NONE, 0, null, null,
          0x0000000000000000L, 0xa706dd2f4d197e6fL, 0x0000000000000000L),
      new Row("41000700001f1aced9f00100000000000003e942000001f44952524120202020000186a0",
          Reject.NONE, 1, new Level(100000, 500, 1), null,
          0x25198a2c82ce2046L, 0x849969f89a523481L, 0xdfbc62ccdb2cdf6bL),
      new Row("41000700001f1aced9f00200000000000003ea420000012c4952524120202020000186a0",
          Reject.NONE, 2, new Level(100000, 800, 2), null,
          0xe10f53c8083d44feL, 0x151c6526e1b71307L, 0x76ddc5d68954f1fcL),
      new Row("46000700001f1aced9f00300000000000003eb53000000c849525241202020200001889454455354",
          Reject.NONE, 3, new Level(100000, 800, 2), new Level(100500, 200, 1),
          0x41d07cbb8d44df42L, 0x2524d35aede498d5L, 0xdf8336e421abc7e6L),
      new Row("41fffe00011f1aced9f00480000000000000015380000001495252422020202077359400",
          Reject.NONE, 4, new Level(100000, 800, 2), new Level(100500, 200, 1),
          0x90e2f917d7a41360L, 0xa8527f6e5b66bae1L, 0x26d5f06ef678aaa6L),
      new Row("45000700021f1aced9f00500000000000003e9000000c80000000000001389",
          Reject.NONE, 4, new Level(100000, 600, 2), new Level(100500, 200, 1),
          0xf98116e0689ac449L, 0x2788d06fe75e41a0L, 0x3a331474fcfab11bL),
      new Row("43000700021f1aced9f00600000000000003eb00000032000000000000138a5900018830",
          Reject.NONE, 4, new Level(100000, 600, 2), new Level(100500, 150, 1),
          0x2e907e2416d26772L, 0x131984ca18381dabL, 0x6468fd1de9c87131L),
      new Row("58000700001f1aced9f00700000000000003ea00000064",
          Reject.NONE, 4, new Level(100000, 500, 2), new Level(100500, 150, 1),
          0x9cba7663c684c805L, 0x321930d9a14f6c37L, 0x32fa38eb79e25f17L),
      new Row("55000700001f1aced9f00800000000000003ea00000000000003ed0000019000018704",
          Reject.NONE, 4, new Level(100100, 400, 1), new Level(100500, 150, 1),
          0x3b32a93effd3439dL, 0xd550bf7067f0a8e3L, 0xfc8c0368f77657f6L),
      new Row("50000700021f1aced9f009000000000000000042000000194952524120202020000187cc000000000000138b",
          Reject.NONE, 4, new Level(100100, 400, 1), new Level(100500, 150, 1),
          0x3b32a93effd3439dL, 0xe863c6f5515227c5L, 0xfc8c0368f77657f6L),
      new Row("45000700021f1aced9f00a00000000000003e90000012c000000000000138c",
          Reject.NONE, 3, new Level(100100, 400, 1), new Level(100500, 150, 1),
          0xad7b0149ec0e726eL, 0x9fb3aa38234918a0L, 0xbba9b5ff093a66c3L),
      new Row("45000700021f1aced9f00b000000000000270f0000000a000000000000138d",
          Reject.UNKNOWN_REF, 3, new Level(100100, 400, 1), new Level(100500, 150, 1),
          0xad7b0149ec0e726eL, 0x951aa85c5718714eL, 0xbba9b5ff093a66c3L),
      new Row("58000700001f1aced9f00c00000000000003ed000001f4",
          Reject.OVER_REDUCE, 3, new Level(100100, 400, 1), new Level(100500, 150, 1),
          0xad7b0149ec0e726eL, 0xff6f14052d38dbfeL, 0xbba9b5ff093a66c3L),
      new Row("41000700001f1aced9f00d00000000000003ed42000000644952524120202020000186a0",
          Reject.DUP_REF, 3, new Level(100100, 400, 1), new Level(100500, 150, 1),
          0xad7b0149ec0e726eL, 0xe6ff3d13907ee746L, 0xbba9b5ff093a66c3L),
      new Row("44000900001f1aced9f00e00000000000003ed",
          Reject.LOCATE_MISMATCH, 3, new Level(100100, 400, 1), new Level(100500, 150, 1),
          0xad7b0149ec0e726eL, 0x697a984db8a67c9aL, 0xbba9b5ff093a66c3L),
      new Row("55000700001f1aced9f00f00000000000003ed00000000000003eb0000006400018768",
          Reject.DUP_REF, 3, new Level(100100, 400, 1), new Level(100500, 150, 1),
          0xad7b0149ec0e726eL, 0x8882adcc97d52308L, 0xbba9b5ff093a66c3L),
      new Row("41000700001f1aced9f01000000000000003ee42000000004952524120202020000186a0",
          Reject.ZERO_SHARES, 3, new Level(100100, 400, 1), new Level(100500, 150, 1),
          0xad7b0149ec0e726eL, 0x998b6b9ad0fc5ee0L, 0xbba9b5ff093a66c3L),
      new Row("44fffe00011f1aced9f0118000000000000001",
          Reject.NONE, 2, new Level(100100, 400, 1), new Level(100500, 150, 1),
          0x5e6884eda1af3e50L, 0x77f96eca51cff706L, 0x7456fc74346d8403L),
      new Row("44000700001f1aced9f01200000000000003eb",
          Reject.NONE, 1, new Level(100100, 400, 1), null,
          0xc897f4b66e7000e3L, 0x6fb240d2459aa2f1L, 0xe17ba2bdaf48ee03L),
      new Row("44000700001f1aced9f01300000000000003ed",
          Reject.NONE, 0, null, null,
          0x0000000000000000L, 0xaa9e94c0d5576f27L, 0x0000000000000000L),
      new Row("5300000000417bce6c800043",
          Reject.NONE, 0, null, null,
          0x0000000000000000L, 0x77c5a3f33ae52da9L, 0x0000000000000000L));

  private G1() {}

  static byte[][] messages() {
    return ROWS.stream().map(Row::bytes).toArray(byte[][]::new);
  }
}
