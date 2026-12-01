package irr;

import java.util.HashMap;
import java.util.Map;
import java.util.TreeMap;

/** Live orders, price levels, H, K, V and the counters (SPEC 6, 7.3 to 7.5, 7.7). */
final class Book {
  private record Order(long ref, char side, long shares, long price, int locate) {
    long contribution() {
      return Mix.order(ref, price, shares, locate, side);
    }
  }

  private final Map<Long, Order> orders = new HashMap<>();
  private final Levels levels = new Levels();
  private final long[] rejects = new long[Reject.values().length];
  private final long[] types = new long[256];
  private long unknownTypes;
  private long messages;
  private long stateHash;
  private long chain;

  Reject apply(byte[] msg) {
    Msg parsed = Msg.parse(msg);
    if (parsed instanceof Msg.Unknown) {
      unknownTypes++;
    } else if (msg.length > 0) {
      types[msg[0] & 0xFF]++;
    }
    Reject result = switch (parsed) {
      case Msg.Add m -> add(m);
      case Msg.Reduce m -> reduce(m);
      case Msg.Delete m -> delete(m);
      case Msg.Replace m -> replace(m);
      case Msg.Bad m -> m.reason();
      case Msg.Passive m -> Reject.NONE;
      case Msg.Unknown m -> Reject.NONE;
    };
    if (result != Reject.NONE) {
      rejects[result.ordinal()]++;
    }
    messages++;
    chain = Mix.mix64(chain ^ stateHash);
    return result;
  }

  private Reject add(Msg.Add m) {
    if (m.shares() == 0) {
      return Reject.ZERO_SHARES;
    }
    if (orders.containsKey(m.ref())) {
      return Reject.DUP_REF;
    }
    insert(new Order(m.ref(), m.side(), m.shares(), m.price(), m.locate()));
    return Reject.NONE;
  }

  private Reject reduce(Msg.Reduce m) {
    if (m.shares() == 0) {
      return Reject.ZERO_SHARES;
    }
    Order old = orders.get(m.ref());
    if (old == null) {
      return Reject.UNKNOWN_REF;
    }
    if (old.locate() != m.locate()) {
      return Reject.LOCATE_MISMATCH;
    }
    long left = old.shares() - m.shares();
    if (left < 0) {
      return Reject.OVER_REDUCE;
    }
    remove(old);
    if (left > 0) {
      insert(new Order(old.ref(), old.side(), left, old.price(), old.locate()));
    }
    return Reject.NONE;
  }

  private Reject delete(Msg.Delete m) {
    Order old = orders.get(m.ref());
    if (old == null) {
      return Reject.UNKNOWN_REF;
    }
    if (old.locate() != m.locate()) {
      return Reject.LOCATE_MISMATCH;
    }
    remove(old);
    return Reject.NONE;
  }

  private Reject replace(Msg.Replace m) {
    if (m.shares() == 0) {
      return Reject.ZERO_SHARES;
    }
    Order old = orders.get(m.oldRef());
    if (old == null) {
      return Reject.UNKNOWN_REF;
    }
    if (old.locate() != m.locate()) {
      return Reject.LOCATE_MISMATCH;
    }
    if (orders.containsKey(m.newRef())) {  // the original counts as live
      return Reject.DUP_REF;
    }
    remove(old);
    insert(new Order(m.newRef(), old.side(), m.shares(), m.price(), old.locate()));
    return Reject.NONE;
  }

  private void insert(Order o) {
    orders.put(o.ref(), o);
    stateHash += o.contribution();
    levels.change(o.locate(), o.side(), o.price(), o.shares(), 1);
  }

  private void remove(Order o) {
    orders.remove(o.ref());
    stateHash -= o.contribution();
    levels.change(o.locate(), o.side(), o.price(), -o.shares(), -1);
  }

  long messages() {
    return messages;
  }

  long stateHash() {
    return stateHash;
  }

  long chain() {
    return chain;
  }

  long levelHash() {
    return levels.hash();
  }

  int liveOrders() {
    return orders.size();
  }

  Level best(int locate, char side) {
    return levels.best(locate, side);
  }

  long rejects(Reject reason) {
    return rejects[reason.ordinal()];
  }

  long unknownTypes() {
    return unknownTypes;
  }

  long count(int typeByte) {
    return types[typeByte & 0xFF];
  }

  /** SPEC 7.5 without the queue order: H and the levels are rebuilt from the orders and compared. */
  boolean checkInvariants() {
    long hash = 0;
    Levels rebuilt = new Levels();
    for (Map.Entry<Long, Order> e : orders.entrySet()) {
      Order o = e.getValue();
      if (o.ref() != e.getKey() || o.shares() <= 0) {
        return false;
      }
      hash += o.contribution();
      rebuilt.change(o.locate(), o.side(), o.price(), o.shares(), 1);
    }
    return hash == stateHash && rebuilt.sameAs(levels);
  }
}
