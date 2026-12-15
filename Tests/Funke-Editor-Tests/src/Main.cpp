// The forced test PCH already included doctest's interface; DOCTEST_CONFIG_IMPLEMENT makes this second
// include emit the implementation, which doctest keeps outside its include guard for this case.
#define DOCTEST_CONFIG_IMPLEMENT
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>
