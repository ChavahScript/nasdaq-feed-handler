package irr;

import java.util.HashMap;
import java.util.Map;
import java.util.TreeMap;

/** Non-empty price levels: one map per (locate, side), sorted by price (SPEC 7.4, 8). */
final class Levels {
  /** By 2 * locate for bids and 2 * locate + 1 for asks; a map without levels is not kept. */
  private final Map<Integer, TreeMap<Long, Level>> maps = new HashMap<>();

  private static int key(int locate, char side) {
    return switch (side) {
      case 'B' -> 2 * locate;
      case 'S' -> 2 * locate + 1;
      default -> throw new IllegalArgumentException("side " + (int) side);
    };
  }

  /** Adds to a level (or takes from it, if negative); a level exists while it has orders. */
  void change(int locate, char side, long price, long shares, long orders) {
    TreeMap<Long, Level> map = maps.computeIfAbsent(key(locate, side), k -> new TreeMap<>());
    Level old = map.get(price);
    Level now = old == null
        ? new Level(price, shares, orders)
        : new Level(price, old.shares() + shares, old.orders() + orders);
    if (now.orders() > 0) {
      map.put(price, now);
    } else {
      map.remove(price);
      if (map.isEmpty()) {
        maps.remove(key(locate, side));
      }
    }
  }

  /** The highest bid or the lowest ask, null if that side is empty. */
  Level best(int locate, char side) {
    TreeMap<Long, Level> map = maps.get(key(locate, side));
    if (map == null) {
      return null;
    }
    return (side == 'B' ? map.lastEntry() : map.firstEntry()).getValue();
  }

  /** V of SPEC 6.5, from scratch. */
  long hash() {
    long v = 0;
    for (Map.Entry<Integer, TreeMap<Long, Level>> e : maps.entrySet()) {
      int locate = e.getKey() / 2;
      char side = e.getKey() % 2 == 0 ? 'B' : 'S';
      for (Level l : e.getValue().values()) {
        v += Mix.level(locate, side, l.price(), l.shares(), l.orders());
      }
    }
    return v;
  }

  boolean sameAs(Levels other) {
    return maps.equals(other.maps);
  }
}
