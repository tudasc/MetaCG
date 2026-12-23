// The implicit destructor of Base is not captured, so it has no node in the callgraph.
// The destructor of Derived has to be recorded as overriding the destructor of Root instead.

struct Root {
  virtual ~Root() {}
};

struct Base : Root {};

struct Derived : Base {
  ~Derived() {}
};

int main() {
  Derived d;
  return 0;
}
