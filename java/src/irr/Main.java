package irr;

import java.io.BufferedOutputStream;
import java.io.DataOutputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.PrintStream;

/** Reads records, applies them and prints the lines of SPEC 7.7; exit codes of SPEC 15. */
final class Main {
  private static final String USAGE =
      "usage: java -cp build/java irr.Main [--hashlog FILE] [--limit N] [--checkpoint N] < records";

  private record Options(String hashLog, long limit, long checkpoint) {
    static Options parse(String[] args) {
      String hashLog = null;
      long limit = Long.MAX_VALUE;
      long checkpoint = 1_000_000;
      for (int i = 0; i < args.length; i += 2) {
        if (i + 1 == args.length) {
          throw new IllegalArgumentException(args[i] + ": unknown, or its value is missing");
        }
        String value = args[i + 1];
        switch (args[i]) {
          case "--hashlog" -> hashLog = value;
          case "--limit" -> limit = number(value, 0);
          case "--checkpoint" -> checkpoint = number(value, 1);
          default -> throw new IllegalArgumentException(args[i] + ": unknown");
        }
      }
      return new Options(hashLog, limit, checkpoint);
    }

    private static long number(String s, long smallest) {
      if (!s.matches("[0-9]+")) {  // parseLong also takes a sign and digits of other scripts
        throw new IllegalArgumentException(s + ": not a number");
      }
      long n = Long.parseLong(s);  // its exception is an IllegalArgumentException
      if (n < smallest) {
        throw new IllegalArgumentException(s + ": must be at least " + smallest);
      }
      return n;
    }
  }

  private Main() {}

  static int run(String[] args, InputStream in, PrintStream out) throws IOException {
    Options options;
    try {
      options = Options.parse(args);
    } catch (IllegalArgumentException e) {
      System.err.println(e.getMessage() + "\n" + USAGE);
      return 1;
    }
    try (OutputStream file = options.hashLog() == null
            ? OutputStream.nullOutputStream()
            : new FileOutputStream(options.hashLog());
        DataOutputStream log = new DataOutputStream(new BufferedOutputStream(file, 1 << 16))) {
      ItchReader reader = new ItchReader(in);
      Book book = new Book();
      while (book.messages() < options.limit()) {
        byte[] message = reader.next();
        if (message == null) {
          break;
        }
        book.apply(message);
        log.writeLong(book.stateHash());
        if (book.messages() % options.checkpoint() == 0) {
          line(out, "checkpoint n=" + book.messages() + " live=" + book.liveOrders() + hashes(book));
        }
      }
      log.flush();
      report(book, reader.end(), out);
      out.flush();
      return out.checkError() ? 1 : exitCode(book, reader.end());
    } catch (IOException e) {
      System.err.println("input or output failed: " + e);
      return 1;
    }
  }

  private static void report(Book book, ItchReader.End end, PrintStream out) {
    line(out, "end=" + switch (end) {
      case NONE -> "limit";
      case EOF -> "eof";
      case MARKER, TRAILING -> "marker";
      case TRUNCATED -> "truncated";
    });
    if (end == ItchReader.End.TRAILING) {
      System.err.println("there are bytes after the end record");
    }
    line(out, "messages=" + book.messages() + " unknown_types=" + book.unknownTypes()
        + " live=" + book.liveOrders() + hashes(book));
    StringBuilder rejects = new StringBuilder("rejects");
    for (Reject r : Reject.values()) {
      if (r != Reject.NONE) {
        rejects.append(' ').append(r.label()).append('=').append(book.rejects(r));
      }
    }
    line(out, rejects.toString());
    StringBuilder types = new StringBuilder("types");
    for (int t = 0; t < 256; t++) {
      if (book.count(t) > 0) {
        types.append(' ').append((char) t).append('=').append(book.count(t));
      }
    }
    line(out, types.toString());
  }

  private static String hashes(Book book) {
    return String.format(" H=%016x K=%016x V=%016x",
        book.stateHash(), book.chain(), book.levelHash());
  }

  /** The separator is the same on every system, because the output is compared with diff. */
  private static void line(PrintStream out, String s) {
    out.print(s + "\n");
  }

  private static int exitCode(Book book, ItchReader.End end) {
    if (end == ItchReader.End.TRAILING) {
      return 3;
    }
    if (end == ItchReader.End.TRUNCATED) {
      return 4;
    }
    for (Reject r : Reject.values()) {
      if (book.rejects(r) > 0) {
        return 2;
      }
    }
    return 0;
  }

  public static void main(String[] args) throws IOException {
    System.exit(run(args, System.in, System.out));
  }
}
