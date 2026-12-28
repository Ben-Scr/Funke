#include "EditorTestsPch.hpp"

// MSVC emits doctest's per-file suite reset only once in the PCH object.
// Initialize the empty suite before any test registration, regardless of link order.
#ifdef _MSC_VER
#pragma warning(suppress: 4073)
#pragma init_seg(lib)
DOCTEST_TEST_SUITE_END;
#endif
