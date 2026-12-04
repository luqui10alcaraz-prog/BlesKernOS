/* Exercise the RpcSs running object table through the Win32 COM API. */
#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <stdio.h>

static HRESULT check_running_object_table(void)
{
    IRunningObjectTable *table = NULL;
    IMoniker *key = NULL, *value = NULL, *received = NULL;
    IUnknown *object = NULL;
    DWORD cookie = 0;
    HRESULT hr, revoked;

    hr = GetRunningObjectTable(0, &table);
    if (FAILED(hr)) goto done;
    hr = CreateItemMoniker(L"!", L"BlesKernOS-RpcSs-key", &key);
    if (FAILED(hr)) goto done;
    hr = CreateItemMoniker(L"!", L"BlesKernOS-RpcSs-object", &value);
    if (FAILED(hr)) goto done;
    hr = IRunningObjectTable_Register(table, ROTFLAGS_REGISTRATIONKEEPSALIVE,
                                     (IUnknown *)value, key, &cookie);
    if (FAILED(hr)) goto done;
    hr = IRunningObjectTable_GetObject(table, key, &object);
    if (FAILED(hr)) goto done;
    hr = IUnknown_QueryInterface(object, &IID_IMoniker, (void **)&received);
    if (FAILED(hr)) goto done;
    if (IMoniker_IsEqual(value, received) != S_OK) hr = E_FAIL;

done:
    if (cookie)
    {
        revoked = IRunningObjectTable_Revoke(table, cookie);
        if (SUCCEEDED(hr) && FAILED(revoked)) hr = revoked;
        if (SUCCEEDED(hr) && IRunningObjectTable_IsRunning(table, key) != S_FALSE) hr = E_FAIL;
    }
    if (received) IMoniker_Release(received);
    if (object) IUnknown_Release(object);
    if (value) IMoniker_Release(value);
    if (key) IMoniker_Release(key);
    if (table) IRunningObjectTable_Release(table);
    return hr;
}

int main(void)
{
    HRESULT hr = OleInitialize(NULL);
    if (SUCCEEDED(hr))
    {
        hr = check_running_object_table();
        OleUninitialize();
    }
    if (FAILED(hr))
    {
        printf("[CLASSIC:RPCSS] FAIL HRESULT=%08lx\n", (unsigned long)hr);
        return 1;
    }
    puts("[CLASSIC:RPCSS] PASS register, get and revoke running COM object");
    return 0;
}
