// Test for template instantiations with translation-unit-local lambda types across multiple TUs.
// Both TUs instantiate forwardTo<T> with a lambda in an anonymous namespace. All anonymous namespaces are mangled as
// _GLOBAL__N_1 and the lambdas are numbered per TU, so both instantiations (and both call operators) get the same
// mangled name, although they are distinct functions with internal linkage.
#include "0073.h"

auto lambdaA = [](int x) { return x * 2; };

int useB();

int useA() { return forwardTo(lambdaA)(1); }

int main() {
  return useA()+useB();
}