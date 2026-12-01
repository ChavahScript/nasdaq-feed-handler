package irr;

import java.util.Locale;

/** Why a message was rejected, in the order in which the reasons are printed (SPEC 7.7). */
enum Reject {
  NONE, EMPTY, BAD_LENGTH, BAD_FIELD, ZERO_SHARES, UNKNOWN_REF, LOCATE_MISMATCH, DUP_REF, OVER_REDUCE;

  String label() {
    return name().toLowerCase(Locale.ROOT);
  }
}
