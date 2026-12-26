/* A guest-implemented IUnknown handed to a native COM API that calls
 * through its vtable - the Windows Runtime event-handler shape that
 * stopped win05 (static objects) and the heap-allocated text-services
 * sink shape that stopped win06, without any game code.
 * CoCreateFreeThreadedMarshaler
 * QueryInterfaces and AddRefs the object it is given, so under a host
 * that does not bridge guest vtables the native call tries to execute a
 * guest address; with the vtable bridged it reaches the lifted methods
 * and this prints "com-object ok".
 *
 * Run it like check_import_pointer.c: compile this file, lift it, link
 * the host against that lift, and run the host on the compiled exe. */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Obj Obj;
typedef struct {
    HRESULT (__stdcall *QueryInterface)(Obj *, const GUID *, void **);
    ULONG   (__stdcall *AddRef)(Obj *);
    ULONG   (__stdcall *Release)(Obj *);
} ObjVtbl;
struct Obj { const ObjVtbl *vtbl; long refcount; };

static HRESULT __stdcall ObjQI(Obj *o, const GUID *riid, void **out)
{
    if (memcmp(riid, &IID_IUnknown, sizeof(GUID)) == 0) {
        *out = o;
        InterlockedIncrement(&o->refcount);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}
static ULONG __stdcall ObjAddRef(Obj *o)  { return (ULONG)InterlockedIncrement(&o->refcount); }
static ULONG __stdcall ObjRelease(Obj *o) { return (ULONG)InterlockedDecrement(&o->refcount); }

static const ObjVtbl obj_vtbl = { ObjQI, ObjAddRef, ObjRelease };
static Obj obj = { &obj_vtbl, 1 };

static int exercise(Obj *o, const char *label)
{
    IUnknown *ftm = NULL;
    HRESULT hr = CoCreateFreeThreadedMarshaler((IUnknown *)o, &ftm);
    printf("com-object %s %s (hr %#lx, refcount %ld)\n", label,
           SUCCEEDED(hr) && ftm ? "ok" : "bad",
           (unsigned long)hr, o->refcount);
    if (ftm) IUnknown_Release(ftm);
    return SUCCEEDED(hr) && ftm ? 0 : 1;
}

int main(void)
{
    Obj *heap;
    int bad;
    if (FAILED(CoInitializeEx(NULL, COINIT_MULTITHREADED))) { puts("com-object coinit-failed"); return 2; }
    /* heap first: it shares the static vtable, so exercising the static
     * object first would bridge that vtable and mask whether the host can
     * recognise a heap-allocated guest object at all */
    heap = (Obj *)calloc(1, sizeof *heap);
    if (!heap) { CoUninitialize(); return 2; }
    heap->vtbl = &obj_vtbl;
    heap->refcount = 1;
    bad = exercise(heap, "heap");
    bad |= exercise(&obj, "static");
    free(heap);
    CoUninitialize();
    return bad;
}
