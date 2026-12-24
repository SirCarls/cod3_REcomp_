// Runs every test of the program and returns 0 only when all of them pass.
#include <cstdio>

#include "test_kit.h"

int main() {
  using namespace cod3::camo::tests;
  int failed_tests = 0, checks = 0;
  for (const NamedTest& test : TestList::All()) {
    TestRun run;
    test.body(run);
    checks += run.checks();
    if (run.failures()) {
      ++failed_tests;
      std::printf("FAILED  %s (%d of %d checks)\n", test.name.c_str(), run.failures(), run.checks());
    }
  }
  std::printf("%zu tests, %d checks, %d tests failed\n", TestList::All().size(), checks, failed_tests);
  return failed_tests ? 1 : 0;
}
