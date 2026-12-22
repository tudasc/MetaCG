// Class template argument deduction (CTAD). Deduction guides, whether written by the user or implicitly generated
// from constructors, are only used during overload resolution and never emitted, so they must not become nodes.

template <typename T>
struct Box {
  Box(T v) : val(v) {}
  T get() const { return val; }
  T val;
};

// User-defined deduction guide: const char* deduces Box<int>
Box(const char*) -> Box<int>;

template <typename T, typename U>
struct Pair {
  T first;
  U second;
};

// User-defined deduction guide for an aggregate
template <typename T, typename U>
Pair(T, U) -> Pair<T, U>;

int main() {
  Box b(42);
  Pair p{1, 2.0};
  return b.get() + p.first;
}
