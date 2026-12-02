#pragma once

#include <cmath>
#include <cstdio>
#include <string>

namespace TestHarness
{
    inline int& failures()
    {
        static int count = 0;
        return count;
    }

    inline void check (bool condition, const std::string& message)
    {
        std::printf ("  [%s] %s\n", condition ? "PASS" : "FAIL", message.c_str());
        if (! condition)
            ++failures();
    }

    inline bool approx (double a, double b, double tolerance) { return std::abs (a - b) <= tolerance; }

    inline void section (const char* name) { std::printf ("%s:\n", name); }

    inline int finish()
    {
        std::printf ("\n%s\n", failures() == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED");
        return failures() == 0 ? 0 : 1;
    }
}
