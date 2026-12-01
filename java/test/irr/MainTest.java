package irr;

import static java.nio.charset.StandardCharsets.UTF_8;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertTrue;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.PrintStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.Arrays;
import java.util.HexFormat;
import org.junit.jupiter.api.Test;
import org.junit.jupiter.api.io.TempDir;
import org.junit.jupiter.params.ParameterizedTest;
import org.junit.jupiter.params.provider.ValueSource;

/** SPEC 7.7, 8 and 15. */
final class MainTest {
  private static final String HASH_LOG_SHA =
      "f6351de4759c90eef0f0ed3ad543ba79cfcef554ecd8711e6af004438e89b245";
  private static final String G1_TAIL =
      """
      messages=22 unknown_types=0 live=0 H=0000000000000000 K=77c5a3f33ae52da9 V=0000000000000000
      rejects empty=0 bad_length=0 bad_field=0 zero_shares=1 unknown_ref=1 locate_mismatch=1 dup_ref=2 over_reduce=1
      types A=5 C=1 D=4 E=3 F=1 P=1 R=1 S=2 U=2 X=2
      """;
  private static final byte[] CLEAN = Wire.records(Wire.plain('S', 12));

  @TempDir Path dir;

  private record Result(int code, String out) {}

  private static Result run(InputStream in, String... args) throws IOException {
    ByteArrayOutputStream out = new ByteArrayOutputStream();
    int code = Main.run(args, in, new PrintStream(out, false, UTF_8));
    return new Result(code, out.toString(UTF_8));
  }

  private static Result run(byte[] in, String... args) throws IOException {
    return run(new ByteArrayInputStream(in), args);
  }

  private static byte[] g1() {
    return Wire.records(G1.messages());
  }

  private static String sha256(byte[] b) throws NoSuchAlgorithmException {
    return HexFormat.of().formatHex(MessageDigest.getInstance("SHA-256").digest(b));
  }

  @Test
  void goldenFilesAreTheOnesOfTheDocument() throws NoSuchAlgorithmException {  // TESTING 5.4
    assertEquals(692, g1().length);
    assertEquals(
        "cfc32cc8663ca8a0ce96e5ddc42530e568a094c53adfa1e311a34325cfc221f9", sha256(g1()));
    assertEquals(
        "b64fcbe8daa01477ea492195a25ce7b29f59ac981c702641034fa18e50c35528",
        sha256(Wire.concat(g1(), 0, 0)));
  }

  @Test
  void goldenLines() throws IOException {  // T3.22
    assertEquals(new Result(2, "end=eof\n" + G1_TAIL), run(g1()));
    assertEquals(new Result(2, "end=marker\n" + G1_TAIL), run(Wire.concat(g1(), 0, 0)));
  }

  @Test
  void endsAndExitCodes() throws IOException {  // T3.26
    byte[] marked = Wire.concat(CLEAN, 0, 0);
    String tail =
        """
        messages=1 unknown_types=0 live=0 H=0000000000000000 K=e220a8397b1dcdaf V=0000000000000000
        rejects empty=0 bad_length=0 bad_field=0 zero_shares=0 unknown_ref=0 locate_mismatch=0 dup_ref=0 over_reduce=0
        types S=1
        """;
    assertEquals(new Result(0, "end=eof\n" + tail), run(CLEAN));
    assertEquals(new Result(0, "end=marker\n" + tail), run(marked));
    assertEquals(new Result(4, "end=truncated\n" + tail), run(Wire.concat(CLEAN, 0)));
    assertEquals(new Result(4, "end=truncated\n" + tail), run(Wire.concat(CLEAN, 0, 5, 'S')));
    assertEquals(3, run(Wire.concat(marked, 1)).code());
  }

  @Test
  void trailingAndTruncatedComeBeforeRejects() throws IOException {  // SPEC 15
    assertEquals(3, run(Wire.concat(g1(), 0, 0, 0)).code());
    assertEquals(4, run(Wire.concat(g1(), 0)).code());
  }

  @Test
  void emptyInput() throws IOException {
    String tail =
        """
        messages=0 unknown_types=0 live=0 H=0000000000000000 K=0000000000000000 V=0000000000000000
        rejects empty=0 bad_length=0 bad_field=0 zero_shares=0 unknown_ref=0 locate_mismatch=0 dup_ref=0 over_reduce=0
        types
        """;
    assertEquals(new Result(0, "end=eof\n" + tail), run(new byte[0]));
    assertEquals(new Result(0, "end=marker\n" + tail), run(new byte[2]));
  }

  @Test
  void unknownTypesAloneAreNotAnError() throws IOException {
    Result r = run(Wire.records(new byte[] {1}, new byte[] {(byte) 0xff, 0}));
    assertEquals(0, r.code());
    assertTrue(r.out().contains("messages=2 unknown_types=2 live=0 "));
    assertTrue(r.out().endsWith("\ntypes\n"));
  }

  @Test
  void typesAreSortedByByte() throws IOException {
    Result r = run(Wire.records(Wire.plain('h', 21), Wire.plain('Y', 20), Wire.plain('B', 19)));
    assertTrue(r.out().endsWith("\ntypes B=1 Y=1 h=1\n"));
  }

  private static String checkpoint(int n) {
    G1.Row row = G1.ROWS.get(n - 1);
    return String.format("checkpoint n=%d live=%d H=%016x K=%016x V=%016x%n",
        n, row.live(), row.h(), row.k(), row.v()).replace(System.lineSeparator(), "\n");
  }

  @Test
  void limitAndCheckpoint() throws IOException {  // T3.27
    String out = run(g1(), "--limit", "10", "--checkpoint", "5").out();
    assertEquals(
        checkpoint(5) + checkpoint(10)
            + """
            end=limit
            messages=10 unknown_types=0 live=4 H=3b32a93effd3439d K=d550bf7067f0a8e3 V=fc8c0368f77657f6
            rejects empty=0 bad_length=0 bad_field=0 zero_shares=0 unknown_ref=0 locate_mismatch=0 dup_ref=0 over_reduce=0
            types A=3 C=1 E=1 F=1 R=1 S=1 U=1 X=1
            """,
        out);
    assertEquals(0, run(g1(), "--limit", "10").code());
    assertEquals(2, run(g1(), "--limit", "13").code());
    assertEquals(2, run(g1(), "--checkpoint", "7").code());
  }

  @Test
  void checkpointEveryMessage() throws IOException {
    StringBuilder expected = new StringBuilder();
    for (int n = 1; n <= 22; n++) {
      expected.append(checkpoint(n));
    }
    expected.append("end=eof\n").append(G1_TAIL);
    assertEquals(expected.toString(), run(g1(), "--checkpoint", "1").out());
  }

  @Test
  void limitPastTheEndChangesNothing() throws IOException {
    assertEquals(new Result(2, "end=eof\n" + G1_TAIL), run(g1(), "--limit", "23"));
  }

  @Test
  void limitDoesNotLookPastItsLastMessage() throws IOException {
    byte[] cut = Arrays.copyOf(g1(), g1().length - 1);
    Result r = run(cut, "--limit", "21");
    assertEquals(2, r.code());
    assertTrue(r.out().startsWith("end=limit\nmessages=21 "));
  }

  @Test
  void hashLog() throws IOException, NoSuchAlgorithmException {  // T3.18
    Path log = dir.resolve("h");
    assertEquals(2, run(g1(), "--hashlog", log.toString()).code());
    byte[] b = Files.readAllBytes(log);
    assertEquals(176, b.length);
    assertEquals(HASH_LOG_SHA, sha256(b));
    // A limited run is a prefix, and an old log is replaced.
    run(g1(), "--limit", "9", "--hashlog", log.toString());
    assertEquals(72, Files.size(log));
    assertTrue(Arrays.equals(b, 0, 72, Files.readAllBytes(log), 0, 72));
  }

  @Test
  void hashLogOfATruncatedInput() throws IOException {
    Path log = dir.resolve("h");
    assertEquals(4, run(Wire.concat(g1(), 0), "--hashlog", log.toString()).code());
    assertEquals(176, Files.size(log));
  }

  @ParameterizedTest
  @ValueSource(strings = {
    "--nope", "x", "--limit", "--limit x", "--limit -1", "--checkpoint 0", "--checkpoint -5",
    "--checkpoint", "--hashlog", "--limit 1 2", "--limit 99999999999999999999", "--limit +5",
    "--limit 9223372036854775808", "--checkpoint 9223372036854775808", "--limit \u0665"
  })
  void wrongUsage(String args) throws IOException {
    assertEquals(new Result(1, ""), run(g1(), args.split(" ")));
  }

  @Test
  void largestNumbers() throws IOException {
    Result r = run(g1(), "--limit", "9223372036854775807", "--checkpoint", "9223372036854775807");
    assertEquals(2, r.code());
    assertTrue(r.out().startsWith("end=eof\nmessages=22 "));
    assertEquals(1, run(g1(), "--limit", "").code());
    assertEquals(1, run(g1(), "--limit", " 5").code());
    assertTrue(run(g1(), "--limit", "007").out().startsWith("end=limit\nmessages=7 "));
  }

  @Test
  void hashLogThatCannotBeWritten() throws IOException {
    Path bad = dir.resolve("missing").resolve("h");
    assertEquals(1, run(g1(), "--hashlog", bad.toString()).code());
  }

  @Test
  void inputThatCannotBeRead() throws IOException {
    InputStream broken = new InputStream() {
      @Override
      public int read() throws IOException {
        throw new IOException("broken");
      }
    };
    assertEquals(1, run(broken).code());
  }
}
