/* Tests: TS2_MUTE=1 silences the game, for runs in the background while the user works on the PC.
   - Sound effects and music: DirectSound (DSOUND.dll #1, DirectSoundCreate). Every secondary buffer gets volume
     control and stays at the minimum volume, whatever the game sets.
   - Films: an AMMultiMediaStream (CoCreateInstance) plays the MPEG sound with its own renderer; once a film is open,
     the filter graph's volume goes to the minimum. */
#define CINTERFACE
#define COBJMACROS
#include <windows.h>
#include <mmsystem.h>
#include <mmreg.h>
#include <dsound.h>
#include <mmstream.h>
#include <amstream.h>
#include <control.h>
#include "log.h"
#include "present.h"

static HRESULT (WINAPI *real_DirectSoundCreate)(LPCGUID, IDirectSound **, IUnknown *);
static HRESULT (WINAPI *real_CreateSoundBuffer)(IDirectSound *, LPCDSBUFFERDESC, IDirectSoundBuffer **, IUnknown *);
static HRESULT (WINAPI *real_SetVolume)(IDirectSoundBuffer *, LONG);
static HRESULT (WINAPI *real_CoCreateInstance)(REFCLSID, IUnknown *, DWORD, REFIID, void **);
static HRESULT (WINAPI *real_OpenFile)(IAMMultiMediaStream *, LPCWSTR, DWORD);

static void patch_slot(void **vtbl, int slot, void *repl, void **orig)
{
    if (vtbl[slot] == repl) return;
    DWORD old;
    VirtualProtect(&vtbl[slot], sizeof(void *), PAGE_READWRITE, &old);
    *orig = vtbl[slot];
    vtbl[slot] = repl;
    VirtualProtect(&vtbl[slot], sizeof(void *), old, &old);
}

BOOL test_muted(void)
{
    static int muted = -1;
    if (muted < 0) {
        char buf[8];
        muted = GetEnvironmentVariableA("TS2_MUTE", buf, sizeof buf) && buf[0] == '1';
    }
    return muted;
}

static HRESULT WINAPI my_SetVolume(IDirectSoundBuffer *buf, LONG volume)
{
    return real_SetVolume(buf, DSBVOLUME_MIN);
}

static HRESULT WINAPI my_CreateSoundBuffer(IDirectSound *ds, LPCDSBUFFERDESC desc, IDirectSoundBuffer **out, IUnknown *outer)
{
    DSBUFFERDESC d = *desc;
    BOOL primary = (d.dwFlags & DSBCAPS_PRIMARYBUFFER) != 0;
    if (!primary) d.dwFlags |= DSBCAPS_CTRLVOLUME;
    HRESULT hr = real_CreateSoundBuffer(ds, &d, out, outer);
    if (SUCCEEDED(hr) && !primary && *out) {
        patch_slot((void **)(*out)->lpVtbl, 15, my_SetVolume, (void **)&real_SetVolume);
        real_SetVolume(*out, DSBVOLUME_MIN);
    }
    return hr;
}

static HRESULT WINAPI my_DirectSoundCreate(LPCGUID guid, IDirectSound **out, IUnknown *outer)
{
    HRESULT hr = real_DirectSoundCreate(guid, out, outer);
    if (SUCCEEDED(hr) && *out) patch_slot((void **)(*out)->lpVtbl, 3, my_CreateSoundBuffer, (void **)&real_CreateSoundBuffer);
    return hr;
}

static HRESULT WINAPI my_OpenFile(IAMMultiMediaStream *ms, LPCWSTR name, DWORD flags)
{
    HRESULT hr = real_OpenFile(ms, name, flags);
    IGraphBuilder *graph = NULL;
    if (SUCCEEDED(hr) && SUCCEEDED(IAMMultiMediaStream_GetFilterGraph(ms, &graph)) && graph) {
        IBasicAudio *audio = NULL;
        if (SUCCEEDED(IGraphBuilder_QueryInterface(graph, &IID_IBasicAudio, (void **)&audio)) && audio) {
            IBasicAudio_put_Volume(audio, -10000);
            IBasicAudio_Release(audio);
        }
        IGraphBuilder_Release(graph);
    }
    return hr;
}

static HRESULT WINAPI my_CoCreateInstance(REFCLSID clsid, IUnknown *outer, DWORD ctx, REFIID iid, void **out)
{
    HRESULT hr = real_CoCreateInstance(clsid, outer, ctx, iid, out);
    if (SUCCEEDED(hr) && *out && IsEqualCLSID(clsid, &CLSID_AMMultiMediaStream) &&
        (IsEqualIID(iid, &IID_IAMMultiMediaStream) || IsEqualIID(iid, &IID_IMultiMediaStream)))
        patch_slot(*(void ***)*out, 16, my_OpenFile, (void **)&real_OpenFile);
    return hr;
}

void audio_install_hooks(HMODULE exe)
{
    if (!test_muted()) return;
    log_line("tests: sound off (TS2_MUTE)");
    hook_iat_ordinal(exe, "DSOUND.dll", 1, my_DirectSoundCreate, (void **)&real_DirectSoundCreate);
    hook_iat(exe, "ole32.dll", "CoCreateInstance", my_CoCreateInstance, (void **)&real_CoCreateInstance);
}
