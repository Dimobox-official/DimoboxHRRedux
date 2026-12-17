// Standalone Squirrel 2.2.5 tests, run from HRVR_Original, without a game or OpenXR.
#include <squirrel.h>
#include <sqstdaux.h>
#include <sqstdmath.h>
#include <sqstdstring.h>
#include <cstdarg>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

static void report(HSQUIRRELVM, const char* text, ...) {
    va_list args;
    va_start(args, text);
    std::vfprintf(stderr, text, args);
    va_end(args);
}

int main() {
    auto vm = sq_open(1024);
    sq_setprintfunc(vm, report);
    sq_setprinterrfunc(vm, report);
    sqstd_seterrorhandlers(vm);
    sq_pushroottable(vm);
    sqstd_register_mathlib(vm);
    sqstd_register_stringlib(vm);
    auto run = [&](const char* path) {
        std::ifstream file(path);
        std::string source(std::istreambuf_iterator<char>{file}, {});
        if (source.empty() || SQ_FAILED(sq_compilebuffer(vm, source.data(), source.size(), path, SQTrue))) {
            std::fprintf(stderr, "Cannot read or compile %s\n", path);
            return false;
        }
        sq_pushroottable(vm);
        if (SQ_FAILED(sq_call(vm, 1, SQFalse, SQTrue))) return false;
        sq_pop(vm, 1);
        return true;
    };
    bool ok = run("tests/xr_world_mock.nut") &&
              run("../HRMOD_modkit/source/main/common/vector.nut") &&
              run("../HRMOD_modkit/source/main/common/quaternion.nut") &&
              run("build/dimobox_xr.nut") && run("build/dimobox_xr.nut") &&
              run("tests/xr_script_test.nut") && run("tests/equipment_test.nut") &&
              run("tests/objects_test.nut") && run("tests/terminal_test.nut") &&
              run("tests/achievements_test.nut") && run("tests/hl2_game_test.nut");
    sq_close(vm);
    return ok ? 0 : 1;
}
