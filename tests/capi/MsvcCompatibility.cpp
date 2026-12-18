#include "../../capi/src/MsvcRuntime.hpp"
#include <iostream>

int main() {
    using namespace pixie::sdk;
    constexpr MsvcToolchain earlier{195136260, 145, 202604};
    constexpr MsvcToolchain later{195237029, 145, 202609};
    int failures = 0;
    const auto check = [&](bool condition, const char* name) {
        std::cout << (condition ? "PASS " : "FAIL ") << name << '\n';
        if (!condition) ++failures;
    };
    check(CompatibleMsvcToolchain(earlier, earlier), "same producer toolchain");
    check(CompatibleMsvcToolchain(earlier, later), "newer compiler and servicing STL in the same family");
    check(!CompatibleMsvcToolchain(later, earlier), "older compiler");
    check(!CompatibleMsvcToolchain(earlier, {later.fullVersion, 146, later.stlUpdate}), "different STL family");
    check(!CompatibleMsvcToolchain(earlier, {later.fullVersion, 145, earlier.stlUpdate - 1}), "older STL update");
    std::string diagnostic;
#ifdef _DEBUG
    constexpr bool debug = true;
#else
    constexpr bool debug = false;
#endif
    check(LoadedMsvcRuntimeAtLeast(_MSC_FULL_VER, debug, diagnostic), "actual loaded CRT satisfies this compiler");
    check(!LoadedMsvcRuntimeAtLeast(199999999, debug, diagnostic), "actual loaded CRT rejects a future compiler requirement");
    return failures == 0 ? 0 : 1;
}
