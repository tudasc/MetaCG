// An inheriting constructor (using Base::Base;) calls the inherited constructor of the base class. Clang represents
// this call as a CXXInheritedCtorInitExpr in the implicit base initializer, not as a CXXConstructExpr. The inheriting
// constructor of Inheriting must have edges to Base::Base(int), just like the constructor of Explicit, which calls
// Base::Base(int) in an explicit base initializer.

void sink(int) {}

struct Base {
  Base(int x) { sink(x); }
  ~Base() {}
};

struct Explicit : Base {
  Explicit(int x) : Base(x) {}
};

struct Inheriting : Base {
  using Base::Base;
};

int main() {
  Explicit e(1);
  Inheriting i(2);
  return 0;
}
