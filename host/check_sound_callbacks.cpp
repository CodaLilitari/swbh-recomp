/* Synthetic Win64 descriptor regression. No SDK, audio, or game assets.
 * Build BOTH halves in an isolated test directory outside the checkout.
 *   cl /nologo /Od /LD /DTEST_SOUND_DLL /Fo:mock.obj check_sound_callbacks.cpp /Fe:fmod.dll
 *   cl /nologo /Od check_sound_callbacks.cpp fmod.lib /Fe:callbacks.exe
 * Run callbacks.exe directly, then through the host built for that fixture.
 * Keep the mock DLL there and away from any real host or game. Its extra
 * fixture ID import is deliberately absent from any production library.
 *
 * The import name and field positions match the host contract. The test
 * classes, callback signatures, results, and all data are invented. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef TEST_SOUND_DLL
#define TEST_API __declspec(dllexport)
#else
#define TEST_API __declspec(dllimport)
#endif

typedef int (*Callback)(int);
struct FMOD_CREATESOUNDEXINFO { uint64_t words[28]; };
static_assert(sizeof(FMOD_CREATESOUNDEXINFO) == 224 && sizeof(Callback) == 8,
              "This fixture tests the Win64 layout");
static const unsigned offsets[] = { 56, 64, 72, 120, 128, 136, 144, 152, 160 };
enum FMOD_RESULT { BAD = 1, NO_INFO = 2, DATA_ONLY = 3, FOUR = 4, ALL = 5 };

extern "C" TEST_API int SyntheticSoundFixtureId(void);
namespace FMOD {
class Sound {};
class System {
public:
    FMOD_CREATESOUNDEXINFO expected;
    FMOD_CREATESOUNDEXINFO *original;
    Sound token;
    TEST_API FMOD_RESULT createSound(const char *, unsigned,
                                   FMOD_CREATESOUNDEXINFO *, Sound **);
};
}

#ifdef TEST_SOUND_DLL
extern "C" TEST_API int SyntheticSoundFixtureId(void) { return 22409; }

FMOD_RESULT FMOD::System::createSound(const char *name, unsigned mask,
                                      FMOD_CREATESOUNDEXINFO *info,
                                      FMOD::Sound **out)
{
    if (!name || name[0] != 'T' || !out || *out) return BAD;
    *out = &token;
    if (!info) return !original && !mask ? NO_INFO : BAD;
    if (!original || memcmp(original, &expected, sizeof expected)) return BAD;
    FMOD_CREATESOUNDEXINFO observed = *info;
    for (unsigned i = 0; i < 9; ++i) {
        unsigned slot = offsets[i] / 8;
        if (mask & (1u << i)) {
            Callback cb = reinterpret_cast<Callback>(observed.words[slot]);
            if (!cb || cb(100 + i) != int(101 + 2 * i)) return BAD;
            observed.words[slot] = expected.words[slot];
        }
    }
    // Includes all non-callback bytes and all inactive callback fields.
    if (memcmp(&observed, &expected, sizeof expected)) return BAD;
    if (!mask) return info == original ? DATA_ONLY : BAD;
    return mask == 0x78 ? FOUR : mask == 0x1ff ? ALL : BAD;
}
#else
static unsigned calls, seen;
template<unsigned I> static int callback(int x)
{
    ++calls;
    seen |= 1u << I;
    return x + 1 + I;
}

static int check(unsigned mask, unsigned count, FMOD_RESULT result)
{
    static const Callback callbacks[] = {
        callback<0>, callback<1>, callback<2>, callback<3>, callback<4>,
        callback<5>, callback<6>, callback<7>, callback<8>
    };
    FMOD::System sys;
    FMOD_CREATESOUNDEXINFO info;
    memset(&info, 0x5a, sizeof info);
    uint32_t bytes = sizeof info;
    memcpy(&info, &bytes, sizeof bytes);
    // A code-valued token outside the callback fields must remain untouched.
    info.words[14] = reinterpret_cast<uintptr_t>(callbacks[0]);
    for (unsigned i = 0; i < 9; ++i)
        info.words[offsets[i] / 8] = mask & (1u << i)
            ? reinterpret_cast<uintptr_t>(callbacks[i]) : 0;
    sys.expected = info;
    sys.original = result == NO_INFO ? nullptr : &info;
    FMOD::Sound *out = nullptr;
    calls = seen = 0;
    FMOD_RESULT actual = sys.createSound("Test", mask, sys.original, &out);
    int ok = actual == result && out == &sys.token && seen == mask &&
             calls == count && !memcmp(&info, &sys.expected, sizeof info);
    printf("sound callbacks %s (result=%d mask=%u calls=%u)\n",
           ok ? "ok" : "bad", int(actual), seen, calls);
    return ok;
}

int main()
{
    if (SyntheticSoundFixtureId() != 22409) return 2;
    return check(0, 0, NO_INFO) && check(0, 0, DATA_ONLY) &&
           check(0x78, 4, FOUR) && check(0x1ff, 9, ALL) ? 0 : 1;
}
#endif
