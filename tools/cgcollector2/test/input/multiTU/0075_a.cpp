// Foo is static and defined. Multiple definitions are allowed and need to be kept separate in the graph

static foo() { return 0; }
int bar();
int main() { return foo() + bar(); }