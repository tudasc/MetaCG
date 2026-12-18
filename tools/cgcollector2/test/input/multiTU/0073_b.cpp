// Counterpart of 0073_a.cpp: a different lambda in an anonymous namespace, forwarded through the same template
#include "0073.h"

auto lambdaB = [](int x) { return x * 2; };

int useB() { return forwardTo(lambdaA)(2); }
