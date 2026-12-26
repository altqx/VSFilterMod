/*
 *  Headless DirectShow parity & integration test for VSFilterMod.
 *
 *  Loads vsfiltermod.dll dynamically via LoadLibraryW + DllGetClassObject
 *  (no registry writes needed), builds in-process DirectShow graphs around
 *  CDirectVobSubFilter, and verifies:
 *    1. COM class factory & interface QIs (IDirectVobSub, IDirectVobSub2,
 *       IAMStreamSelect, ISpecifyPropertyPages, IFilterVersion, IPropertyPage).
 *    2. Byte-identical RGB32 output against CSRI (csri_render CSRI_F_BGR_ on
 *       0x000000 and vsfm_render_native blended on 0x202020) for every CSRI
 *       test case, plus bottom-up RGB32 orientation parity.
 *    3. Embedded MKV ASS stream (MEDIATYPE_Subtitle/MEDIASUBTYPE_ASS) with
 *       IDSMResourceBag carrying both an attached PNG and an embedded TTF font.
 *    4. VobSub external file (.idx/.sub) track selection, delay, hide/show,
 *       plus embedded MKV VobSub stream (MEDIASUBTYPE_VOBSUB).
 *    5. NV12 and P010 video frame delivery smoke tests.
 *
 *  Usage:
 *    dshow_parity_test <vsfiltermod.dll> <csri-cases-dir> <vobsub-dir> <font.ttf>
 */

#include "../../src/dshow/dshow_common.h"
#include "../../src/dshow/IDirectVobSub.h"
#include "../../src/dshow/dsutil/moreuuids.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

// Satisfy BaseClasses' dllentry.obj references in this standalone test exe.
CFactoryTemplate g_Templates[1] = {};
int g_cTemplates = 0;

using namespace vsfm_dshow;

namespace {

const CLSID CLSID_DirectVobSubFilter  = {0x93A22E7A, 0x5091, 0x45ef, {0xBA, 0x61, 0x6D, 0xA2, 0x61, 0x56, 0xA5, 0xD0}};
const CLSID CLSID_DirectVobSubFilter2 = {0x9852A670, 0xF845, 0x491b, {0x9B, 0xE6, 0xEB, 0xD8, 0x41, 0xB8, 0xA6, 0x13}};
const CLSID CLSID_DVSMinimalPPage     = {0x0180E49C, 0x13BF, 0x46db, {0x9A, 0xFD, 0x9F, 0x52, 0x29, 0x2E, 0x1C, 0x22}};

typedef HRESULT (STDAPICALLTYPE* DllGetClassObjectFn)(REFCLSID, REFIID, LPVOID*);

enum { CSRI_F_BGRA = 2, CSRI_F_BGR_ = 0x102 };
struct csri_fmt { int pixfmt; unsigned width, height; };
struct csri_frame { int pixfmt; unsigned char* planes[4]; ptrdiff_t strides[4]; };

typedef void* (*csri_renderer_default_fn)(void);
typedef void* (*csri_open_file_fn)(void*, const char*, void*);
typedef void* (*csri_open_mem_fn)(void*, const void*, size_t, void*);
typedef int   (*csri_request_fmt_fn)(void*, const struct csri_fmt*);
typedef void  (*csri_render_fn)(void*, struct csri_frame*, double);
typedef void  (*csri_close_fn)(void*);
typedef int   (*vsfm_hikari_abi_fn)(void);
typedef int   (*vsfm_render_native_fn)(void*, unsigned char*, ptrdiff_t, long long, int*);

struct LoadedDll {
    HMODULE mod = nullptr;
    DllGetClassObjectFn getClassObject = nullptr;
    csri_renderer_default_fn rdef = nullptr;
    csri_open_file_fn openFile = nullptr;
    csri_open_mem_fn openMem = nullptr;
    csri_request_fmt_fn reqFmt = nullptr;
    csri_render_fn render = nullptr;
    csri_close_fn closeInst = nullptr;
    vsfm_hikari_abi_fn hikariAbi = nullptr;
    vsfm_render_native_fn renderNative = nullptr;

    bool Load(const std::wstring& path)
    {
        mod = LoadLibraryW(path.c_str());
        if (!mod)
            return false;
        getClassObject = reinterpret_cast<DllGetClassObjectFn>(GetProcAddress(mod, "DllGetClassObject"));
        rdef = reinterpret_cast<csri_renderer_default_fn>(GetProcAddress(mod, "csri_renderer_default"));
        openFile = reinterpret_cast<csri_open_file_fn>(GetProcAddress(mod, "csri_open_file"));
        openMem = reinterpret_cast<csri_open_mem_fn>(GetProcAddress(mod, "csri_open_mem"));
        reqFmt = reinterpret_cast<csri_request_fmt_fn>(GetProcAddress(mod, "csri_request_fmt"));
        render = reinterpret_cast<csri_render_fn>(GetProcAddress(mod, "csri_render"));
        closeInst = reinterpret_cast<csri_close_fn>(GetProcAddress(mod, "csri_close"));
        hikariAbi = reinterpret_cast<vsfm_hikari_abi_fn>(GetProcAddress(mod, "vsfm_hikari_abi"));
        renderNative = reinterpret_cast<vsfm_render_native_fn>(GetProcAddress(mod, "vsfm_render_native"));
        return getClassObject && rdef && openFile && openMem && reqFmt && render && closeInst && hikariAbi && renderNative;
    }

    template <typename T>
    HRESULT CreateObject(REFCLSID clsid, ComPtr<T>& out) const
    {
        ComPtr<IClassFactory> cf;
        HRESULT hr = getClassObject(clsid, IID_IClassFactory, reinterpret_cast<void**>(&cf));
        if (FAILED(hr) || !cf)
            return hr;
        return cf->CreateInstance(nullptr, __uuidof(T), reinterpret_cast<void**>(&out));
    }
};

std::string WideToUtf8(const std::wstring& w)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1)
        return {};
    std::string out(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, &out[0], n, nullptr, nullptr);
    return out;
}

bool ReadFileBytes(const std::wstring& path, std::vector<BYTE>& out)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER sz = {};
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart <= 0) {
        CloseHandle(h);
        return false;
    }
    out.resize(static_cast<size_t>(sz.QuadPart));
    DWORD read = 0;
    BOOL ok = ReadFile(h, out.data(), static_cast<DWORD>(out.size()), &read, nullptr);
    CloseHandle(h);
    return ok && read == out.size();
}

// ---------------------------------------------------------------------------
// Synthetic in-process DirectShow video source, video sink, and subtitle source
// ---------------------------------------------------------------------------

class CTestVideoOutPin : public CBaseOutputPin
{
    CMediaType m_mt;

public:
    CTestVideoOutPin(CBaseFilter* pFilter, CCritSec* pLock, HRESULT* phr, const CMediaType& mt)
        : CBaseOutputPin(NAME("CTestVideoOutPin"), pFilter, pLock, phr, L"VideoOut")
        , m_mt(mt)
    {
    }

    HRESULT CheckMediaType(const CMediaType* pmt) override
    {
        return (*pmt == m_mt) ? S_OK : E_FAIL;
    }

    HRESULT GetMediaType(int iPosition, CMediaType* pMediaType) override
    {
        if (iPosition < 0) return E_INVALIDARG;
        if (iPosition > 0) return VFW_S_NO_MORE_ITEMS;
        *pMediaType = m_mt;
        return S_OK;
    }

    HRESULT DecideBufferSize(IMemAllocator* pAlloc, ALLOCATOR_PROPERTIES* pProps) override
    {
        pProps->cBuffers = 1;
        pProps->cbBuffer = static_cast<long>(m_mt.lSampleSize);
        pProps->cbAlign = 1;
        pProps->cbPrefix = 0;
        ALLOCATOR_PROPERTIES actual;
        return pAlloc->SetProperties(pProps, &actual);
    }

    HRESULT DeliverFrame(const BYTE* data, size_t size, REFERENCE_TIME rtStart, REFERENCE_TIME rtStop)
    {
        ComPtr<IMediaSample> pSample;
        HRESULT hr = GetDeliveryBuffer(&pSample, &rtStart, &rtStop, 0);
        if (FAILED(hr))
            return hr;
        BYTE* dst = nullptr;
        if (FAILED(hr = pSample->GetPointer(&dst)) || !dst)
            return hr;
        if (static_cast<size_t>(pSample->GetSize()) < size)
            return E_FAIL;
        std::memcpy(dst, data, size);
        pSample->SetActualDataLength(static_cast<long>(size));
        pSample->SetTime(&rtStart, &rtStop);
        pSample->SetSyncPoint(TRUE);
        return Deliver(pSample.Get());
    }
};

class CTestVideoSource : public CBaseFilter
{
    CCritSec m_lock;
    CTestVideoOutPin* m_pin;

public:
    CTestVideoSource(const CMediaType& mt, HRESULT* phr)
        : CBaseFilter(NAME("CTestVideoSource"), nullptr, &m_lock, GUID_NULL)
    {
        m_pin = new CTestVideoOutPin(this, &m_lock, phr, mt);
    }

    ~CTestVideoSource() override { delete m_pin; }
    int GetPinCount() override { return 1; }
    CBasePin* GetPin(int n) override { return n == 0 ? m_pin : nullptr; }
    CTestVideoOutPin* OutPin() const { return m_pin; }
};

class CTestVideoSinkPin : public CBaseInputPin
{
    CMediaType m_expected;
    std::vector<BYTE> m_lastFrame;

public:
    CTestVideoSinkPin(CBaseFilter* pFilter, CCritSec* pLock, HRESULT* phr, const CMediaType& mt)
        : CBaseInputPin(NAME("CTestVideoSinkPin"), pFilter, pLock, phr, L"VideoIn")
        , m_expected(mt)
    {
    }

    HRESULT CheckMediaType(const CMediaType* pmt) override
    {
        return (pmt->majortype == MEDIATYPE_Video && pmt->subtype == m_expected.subtype) ? S_OK : E_FAIL;
    }

    STDMETHODIMP Receive(IMediaSample* pSample) override
    {
        BYTE* p = nullptr;
        HRESULT hr = pSample->GetPointer(&p);
        if (FAILED(hr) || !p)
            return hr;
        long len = pSample->GetActualDataLength();
        m_lastFrame.assign(p, p + len);
        return S_OK;
    }

    const std::vector<BYTE>& LastFrame() const { return m_lastFrame; }
    void ClearFrame() { m_lastFrame.clear(); }
};

class CTestVideoSink : public CBaseFilter
{
    CCritSec m_lock;
    CTestVideoSinkPin* m_pin;

public:
    CTestVideoSink(const CMediaType& mt, HRESULT* phr)
        : CBaseFilter(NAME("CTestVideoSink"), nullptr, &m_lock, GUID_NULL)
    {
        m_pin = new CTestVideoSinkPin(this, &m_lock, phr, mt);
    }

    ~CTestVideoSink() override { delete m_pin; }
    int GetPinCount() override { return 1; }
    CBasePin* GetPin(int n) override { return n == 0 ? m_pin : nullptr; }
    CTestVideoSinkPin* InPin() const { return m_pin; }
};

struct TestResource {
    std::wstring name;
    std::wstring mime;
    std::vector<BYTE> data;
};

class CTestSubOutPin : public CBaseOutputPin
{
    CMediaType m_mt;

public:
    CTestSubOutPin(CBaseFilter* pFilter, CCritSec* pLock, HRESULT* phr, const CMediaType& mt)
        : CBaseOutputPin(NAME("CTestSubOutPin"), pFilter, pLock, phr, L"SubOut")
        , m_mt(mt)
    {
    }

    HRESULT CheckMediaType(const CMediaType* pmt) override { return (*pmt == m_mt) ? S_OK : E_FAIL; }
    HRESULT GetMediaType(int iPosition, CMediaType* pMediaType) override
    {
        if (iPosition < 0) return E_INVALIDARG;
        if (iPosition > 0) return VFW_S_NO_MORE_ITEMS;
        *pMediaType = m_mt;
        return S_OK;
    }

    HRESULT DecideBufferSize(IMemAllocator* pAlloc, ALLOCATOR_PROPERTIES* pProps) override
    {
        pProps->cBuffers = 2;
        pProps->cbBuffer = 65536;
        pProps->cbAlign = 1;
        pProps->cbPrefix = 0;
        ALLOCATOR_PROPERTIES actual;
        return pAlloc->SetProperties(pProps, &actual);
    }

    HRESULT DeliverPacket(const void* data, size_t len, REFERENCE_TIME rtStart, REFERENCE_TIME rtStop)
    {
        ComPtr<IMediaSample> pSample;
        HRESULT hr = GetDeliveryBuffer(&pSample, &rtStart, &rtStop, 0);
        if (FAILED(hr))
            return hr;
        BYTE* dst = nullptr;
        if (FAILED(hr = pSample->GetPointer(&dst)) || !dst)
            return hr;
        if (static_cast<size_t>(pSample->GetSize()) < len)
            return E_FAIL;
        std::memcpy(dst, data, len);
        pSample->SetActualDataLength(static_cast<long>(len));
        pSample->SetTime(&rtStart, &rtStop);
        return Deliver(pSample.Get());
    }
};

class CTestSubSource : public CBaseFilter, public IDSMResourceBag
{
    CCritSec m_lock;
    CTestSubOutPin* m_pin;
    std::vector<TestResource> m_resources;

public:
    CTestSubSource(const CMediaType& mt, std::vector<TestResource> resources, HRESULT* phr)
        : CBaseFilter(NAME("CTestSubSource"), nullptr, &m_lock, GUID_NULL)
        , m_resources(std::move(resources))
    {
        m_pin = new CTestSubOutPin(this, &m_lock, phr, mt);
    }

    ~CTestSubSource() override { delete m_pin; }

    DECLARE_IUNKNOWN;
    STDMETHODIMP NonDelegatingQueryInterface(REFIID riid, void** ppv) override
    {
        return
            QI(IDSMResourceBag)
            CBaseFilter::NonDelegatingQueryInterface(riid, ppv);
    }

    int GetPinCount() override { return 1; }
    CBasePin* GetPin(int n) override { return n == 0 ? m_pin : nullptr; }
    CTestSubOutPin* OutPin() const { return m_pin; }

    STDMETHODIMP_(DWORD) ResGetCount() override { return static_cast<DWORD>(m_resources.size()); }
    STDMETHODIMP ResGet(DWORD iIndex, BSTR* ppName, BSTR* ppDesc, BSTR* ppMime,
                        BYTE** ppData, DWORD* pDataLen, DWORD_PTR* pTag) override
    {
        if (iIndex >= m_resources.size())
            return E_INVALIDARG;
        const auto& r = m_resources[iIndex];
        if (ppName) *ppName = SysAllocString(r.name.c_str());
        if (ppDesc) *ppDesc = SysAllocString(L"");
        if (ppMime) *ppMime = SysAllocString(r.mime.c_str());
        if (ppData) {
            *ppData = static_cast<BYTE*>(CoTaskMemAlloc(r.data.size()));
            if (!*ppData) return E_OUTOFMEMORY;
            std::memcpy(*ppData, r.data.data(), r.data.size());
        }
        if (pDataLen) *pDataLen = static_cast<DWORD>(r.data.size());
        if (pTag) *pTag = 0;
        return S_OK;
    }
    STDMETHODIMP ResSet(DWORD, LPCWSTR, LPCWSTR, LPCWSTR, BYTE*, DWORD, DWORD_PTR) override { return E_NOTIMPL; }
    STDMETHODIMP ResAppend(LPCWSTR, LPCWSTR, LPCWSTR, BYTE*, DWORD, DWORD_PTR) override { return E_NOTIMPL; }
    STDMETHODIMP ResRemoveAt(DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP ResRemoveAll(DWORD_PTR) override { return E_NOTIMPL; }
};

CMediaType MakeVideoMediaType(const GUID& subtype, int w, int h, WORD bpp, DWORD compression, size_t imageSize)
{
    CMediaType mt;
    mt.majortype = MEDIATYPE_Video;
    mt.subtype = subtype;
    mt.formattype = FORMAT_VideoInfo;
    mt.bFixedSizeSamples = TRUE;
    mt.lSampleSize = static_cast<ULONG>(imageSize);
    auto* vih = reinterpret_cast<VIDEOINFOHEADER*>(mt.AllocFormatBuffer(sizeof(VIDEOINFOHEADER)));
    std::memset(vih, 0, sizeof(VIDEOINFOHEADER));
    vih->AvgTimePerFrame = 400000; // 25 fps
    vih->rcSource = {0, 0, w, std::abs(h)};
    vih->rcTarget = {0, 0, w, std::abs(h)};
    vih->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    vih->bmiHeader.biWidth = w;
    vih->bmiHeader.biHeight = h;
    vih->bmiHeader.biPlanes = 1;
    vih->bmiHeader.biBitCount = bpp;
    vih->bmiHeader.biCompression = compression;
    vih->bmiHeader.biSizeImage = static_cast<DWORD>(imageSize);
    return mt;
}

CMediaType MakeSubtitleMediaType(const GUID& subtype, const char* isoLang, const wchar_t* trackName,
                                 const void* codecPrivate, size_t codecPrivateLen)
{
    CMediaType mt;
    mt.majortype = vsfm_guid::MEDIATYPE_Subtitle;
    mt.subtype = subtype;
    mt.formattype = vsfm_guid::FORMAT_SubtitleInfo;
    const size_t total = sizeof(SUBTITLEINFO) + codecPrivateLen;
    BYTE* buf = mt.AllocFormatBuffer(static_cast<ULONG>(total));
    std::memset(buf, 0, total);
    auto* psi = reinterpret_cast<SUBTITLEINFO*>(buf);
    psi->dwOffset = sizeof(SUBTITLEINFO);
    if (isoLang)
        strncpy_s(psi->IsoLang, isoLang, 3);
    if (trackName)
        wcsncpy_s(psi->TrackName, trackName, _TRUNCATE);
    if (codecPrivate && codecPrivateLen > 0)
        std::memcpy(buf + sizeof(SUBTITLEINFO), codecPrivate, codecPrivateLen);
    return mt;
}

ComPtr<IPin> FindFilterPin(IBaseFilter* pFilter, PIN_DIRECTION dir, int index = 0)
{
    ComPtr<IEnumPins> pEP;
    if (FAILED(pFilter->EnumPins(&pEP)) || !pEP)
        return nullptr;
    int seen = 0;
    for (ComPtr<IPin> pPin; pEP->Next(1, &pPin, nullptr) == S_OK; pPin = nullptr) {
        PIN_DIRECTION pd;
        if (SUCCEEDED(pPin->QueryDirection(&pd)) && pd == dir) {
            if (seen == index)
                return pPin;
            seen++;
        }
    }
    return nullptr;
}

struct GraphHarness {
    ComPtr<IGraphBuilder> graph;
    ComPtr<IBaseFilter> dvsFilter;
    ComPtr<IDirectVobSub> dvs;
    ComPtr<CTestVideoSource> src;
    ComPtr<CTestVideoSink> sink;
    ComPtr<CTestSubSource> subSrc;

    bool Build(const LoadedDll& dll, const CMediaType& videoMt,
               const CMediaType* subMt = nullptr, std::vector<TestResource> resources = {},
               const CMediaType* sinkMt = nullptr)
    {
        if (FAILED(graph.CoCreateInstance(CLSID_FilterGraph)))
            return false;
        if (FAILED(dll.CreateObject(CLSID_DirectVobSubFilter, dvsFilter)))
            return false;
        dvs = dvsFilter.As<IDirectVobSub>();
        if (!dvs)
            return false;

        // Deterministic defaults independent of host registry.
        dvs->put_PreBuffering(false);
        dvs->put_HideSubtitles(false);
        dvs->put_SubtitleTiming(0, 1000, 1000);
        dvs->put_Placement(false, 50, 90);
        dvs->put_Flip(false, false);
        dvs->put_OSD(false);
        dvs->put_ExtendPicture(0, 0, 0, 384, 288);

        HRESULT hr = S_OK;
        src = new CTestVideoSource(videoMt, &hr);
        sink = new CTestVideoSink(sinkMt ? *sinkMt : videoMt, &hr);
        if (FAILED(hr))
            return false;

        if (FAILED(graph->AddFilter(src.Get(), L"VideoSource"))) return false;
        if (FAILED(graph->AddFilter(dvsFilter.Get(), L"DirectVobSub"))) return false;
        if (FAILED(graph->AddFilter(sink.Get(), L"VideoSink"))) return false;

        if (subMt) {
            subSrc = new CTestSubSource(*subMt, std::move(resources), &hr);
            if (FAILED(hr)) return false;
            if (FAILED(graph->AddFilter(subSrc.Get(), L"SubSource"))) return false;
        }

        ComPtr<IPin> dvsVideoIn = FindFilterPin(dvsFilter.Get(), PINDIR_INPUT, 0);
        ComPtr<IPin> dvsVideoOut = FindFilterPin(dvsFilter.Get(), PINDIR_OUTPUT, 0);
        if (!dvsVideoIn || !dvsVideoOut)
            return false;

        if (FAILED(graph->ConnectDirect(src->OutPin(), dvsVideoIn.Get(), &videoMt)))
            return false;
        if (FAILED(graph->ConnectDirect(dvsVideoOut.Get(), sink->InPin(), sinkMt ? nullptr : &videoMt)))
            return false;

        if (subSrc) {
            ComPtr<IPin> dvsSubIn = FindFilterPin(dvsFilter.Get(), PINDIR_INPUT, 1);
            if (!dvsSubIn)
                return false;
            if (FAILED(graph->ConnectDirect(subSrc->OutPin(), dvsSubIn.Get(), subMt)))
                return false;
        }

        return true;
    }

    bool Start()
    {
        if (FAILED(src->Run(0))) return false;
        if (subSrc && FAILED(subSrc->Run(0))) return false;
        if (FAILED(dvsFilter->Run(0))) return false;
        if (FAILED(sink->Run(0))) return false;
        src->OutPin()->DeliverNewSegment(0, 600000000LL, 1.0);
        if (subSrc)
            subSrc->OutPin()->DeliverNewSegment(0, 600000000LL, 1.0);
        return true;
    }

    void Stop()
    {
        if (src) src->Stop();
        if (subSrc) subSrc->Stop();
        if (dvsFilter) dvsFilter->Stop();
        if (sink) sink->Stop();
    }
};

// Render via CSRI CSRI_F_BGR_ on solid background (bgBBGGRR, bga=0).
bool RenderCsriBgr_(const LoadedDll& dll, const std::wstring& scriptPath,
                    int w, int h, double tSec, DWORD bg, std::vector<BYTE>& out)
{
    void* rend = dll.rdef();
    std::string u8 = WideToUtf8(scriptPath);
    void* inst = dll.openFile(rend, u8.c_str(), nullptr);
    if (!inst)
        return false;
    csri_fmt fmt = {CSRI_F_BGR_, static_cast<unsigned>(w), static_cast<unsigned>(h)};
    if (dll.reqFmt(inst, &fmt) != 0) {
        dll.closeInst(inst);
        return false;
    }
    out.resize(static_cast<size_t>(w) * h * 4);
    for (int i = 0; i < w * h; i++)
        std::memcpy(out.data() + i * 4, &bg, 4);
    csri_frame fr = {};
    fr.pixfmt = CSRI_F_BGR_;
    fr.planes[0] = out.data();
    fr.strides[0] = w * 4;
    dll.render(inst, &fr, tSec);
    dll.closeInst(inst);
    return true;
}

// Render via vsfm_render_native + MSP_RGB32 AlphaBlt blend onto solid background.
bool RenderCsriNativeOnBg(const LoadedDll& dll, const std::wstring& scriptPath,
                          int w, int h, int64_t timeMs, DWORD bg, std::vector<BYTE>& out)
{
    void* rend = dll.rdef();
    std::string u8 = WideToUtf8(scriptPath);
    void* inst = dll.openFile(rend, u8.c_str(), nullptr);
    if (!inst)
        return false;
    csri_fmt fmt = {CSRI_F_BGRA, static_cast<unsigned>(w), static_cast<unsigned>(h)};
    if (dll.reqFmt(inst, &fmt) != 0) {
        dll.closeInst(inst);
        return false;
    }
    std::vector<BYTE> surf(static_cast<size_t>(w) * h * 4);
    for (int i = 0; i < w * h; i++) {
        surf[i * 4 + 0] = 0;
        surf[i * 4 + 1] = 0;
        surf[i * 4 + 2] = 0;
        surf[i * 4 + 3] = 255;
    }
    int box[4] = {};
    if (dll.renderNative(inst, surf.data(), w * 4, timeMs, box) != 0) {
        dll.closeInst(inst);
        return false;
    }
    dll.closeInst(inst);

    out.resize(static_cast<size_t>(w) * h * 4);
    for (int i = 0; i < w * h; i++) {
        DWORD d = bg;
        const BYTE* s = surf.data() + i * 4;
        if (s[3] < 0xff) {
            const DWORD sp = *reinterpret_cast<const DWORD*>(s);
            d = ((((d & 0x00ff00ff) * s[3]) >> 8) + (sp & 0x00ff00ff) & 0x00ff00ff)
              | ((((d & 0x0000ff00) * s[3]) >> 8) + (sp & 0x0000ff00) & 0x0000ff00);
        }
        std::memcpy(out.data() + i * 4, &d, 4);
    }
    return true;
}

bool TestComRegistrationAndInterfaces(const LoadedDll& dll)
{
    ComPtr<IBaseFilter> f1, f2;
    if (FAILED(dll.CreateObject(CLSID_DirectVobSubFilter, f1)) || !f1) {
        std::printf("FAIL: CreateObject(CLSID_DirectVobSubFilter)\n");
        return false;
    }
    if (FAILED(dll.CreateObject(CLSID_DirectVobSubFilter2, f2)) || !f2) {
        std::printf("FAIL: CreateObject(CLSID_DirectVobSubFilter2)\n");
        return false;
    }
    if (!f1.As<IDirectVobSub>() || !f1.As<IDirectVobSub2>()
        || !f1.As<IAMStreamSelect>() || !f1.As<ISpecifyPropertyPages>()
        || !f1.As<IFilterVersion>()) {
        std::printf("FAIL: missing expected DirectVobSub COM interfaces\n");
        return false;
    }
    CAUUID pages = {};
    if (FAILED(f1.As<ISpecifyPropertyPages>()->GetPages(&pages)) || pages.cElems != 1
        || pages.pElems[0] != CLSID_DVSMinimalPPage) {
        std::printf("FAIL: ISpecifyPropertyPages::GetPages mismatch\n");
        return false;
    }
    CoTaskMemFree(pages.pElems);

    ComPtr<IPropertyPage> pp;
    if (FAILED(dll.CreateObject(CLSID_DVSMinimalPPage, pp)) || !pp) {
        std::printf("FAIL: CreateObject(CLSID_DVSMinimalPPage)\n");
        return false;
    }
    std::printf("PASS: COM class factory & interfaces\n");
    return true;
}

bool TestCsriByteParity(const LoadedDll& dll, const std::wstring& casesDir)
{
    static const wchar_t* const kCases[] = {
        L"text", L"img_path", L"img_offset", L"img_backslash_offset",
        L"img_offset_spaces", L"img_offset_anim", L"img_attached",
        L"img_attached_offset", L"img_attached_by_path", L"img_attached_case",
        L"img_attached_packed", L"graphics_before_styles", L"alpha"
    };

    const int w = 640, h = 360;
    const size_t frameBytes = static_cast<size_t>(w) * h * 4;
    CMediaType mtTopDown = MakeVideoMediaType(MEDIASUBTYPE_RGB32, w, -h, 32, BI_RGB, frameBytes);

    GraphHarness g;
    if (!g.Build(dll, mtTopDown) || !g.Start()) {
        std::printf("FAIL: build/start RGB32 top-down graph\n");
        return false;
    }

    std::vector<BYTE> blackIn(frameBytes, 0);
    std::vector<BYTE> greyIn(frameBytes, 0);
    const DWORD grey = 0x00202020;
    for (int i = 0; i < w * h; i++)
        std::memcpy(greyIn.data() + i * 4, &grey, 4);

    for (const wchar_t* name : kCases) {
        std::wstring script = casesDir + L"\\" + name + L".ass";
        if (FAILED(g.dvs->put_FileName(const_cast<LPWSTR>(script.c_str())))) {
            std::printf("FAIL: put_FileName(%ls)\n", name);
            g.Stop();
            return false;
        }

        // 1) Byte-identical against csri_render(CSRI_F_BGR_) on 0x000000
        g.sink->InPin()->ClearFrame();
        if (FAILED(g.src->OutPin()->DeliverFrame(blackIn.data(), frameBytes, 10000000LL, 10400000LL))) {
            std::printf("FAIL: DeliverFrame(%ls, black)\n", name);
            g.Stop();
            return false;
        }
        std::vector<BYTE> refBlack;
        if (!RenderCsriBgr_(dll, script, w, h, 1.0, 0x00000000, refBlack)) {
            std::printf("FAIL: RenderCsriBgr_(%ls)\n", name);
            g.Stop();
            return false;
        }
        const auto& gotBlack = g.sink->InPin()->LastFrame();
        if (gotBlack.size() != refBlack.size() || std::memcmp(gotBlack.data(), refBlack.data(), refBlack.size()) != 0) {
            std::printf("FAIL: DirectShow != CSRI_F_BGR_ (black) for case %ls\n", name);
            g.Stop();
            return false;
        }

        // 2) Byte-identical against vsfm_render_native blended on 0x202020
        g.sink->InPin()->ClearFrame();
        if (FAILED(g.src->OutPin()->DeliverFrame(greyIn.data(), frameBytes, 10000000LL, 10400000LL))) {
            std::printf("FAIL: DeliverFrame(%ls, grey)\n", name);
            g.Stop();
            return false;
        }
        std::vector<BYTE> refGrey;
        if (!RenderCsriNativeOnBg(dll, script, w, h, 1000, grey, refGrey)) {
            std::printf("FAIL: RenderCsriNativeOnBg(%ls)\n", name);
            g.Stop();
            return false;
        }
        const auto& gotGrey = g.sink->InPin()->LastFrame();
        if (gotGrey.size() != refGrey.size() || std::memcmp(gotGrey.data(), refGrey.data(), refGrey.size()) != 0) {
            std::printf("FAIL: DirectShow != native-blend (0x202020) for case %ls\n", name);
            g.Stop();
            return false;
        }
    }
    g.Stop();

    // 3) Bottom-up RGB32 (biHeight > 0) matches vertically flipped top-down frame
    CMediaType mtBottomUp = MakeVideoMediaType(MEDIASUBTYPE_RGB32, w, +h, 32, BI_RGB, frameBytes);
    GraphHarness gbu;
    if (!gbu.Build(dll, mtBottomUp) || !gbu.Start()) {
        std::printf("FAIL: build/start RGB32 bottom-up graph\n");
        return false;
    }
    std::wstring script = casesDir + L"\\img_path.ass";
    if (FAILED(gbu.dvs->put_FileName(const_cast<LPWSTR>(script.c_str())))
        || FAILED(gbu.src->OutPin()->DeliverFrame(blackIn.data(), frameBytes, 10000000LL, 10400000LL))) {
        std::printf("FAIL: bottom-up RGB32 render\n");
        gbu.Stop();
        return false;
    }
    std::vector<BYTE> refTopDown;
    RenderCsriBgr_(dll, script, w, h, 1.0, 0x00000000, refTopDown);
    const auto& gotBu = gbu.sink->InPin()->LastFrame();
    for (int y = 0; y < h; y++) {
        if (std::memcmp(gotBu.data() + (h - 1 - y) * w * 4, refTopDown.data() + y * w * 4, w * 4) != 0) {
            std::printf("FAIL: bottom-up RGB32 row %d mismatch\n", y);
            gbu.Stop();
            return false;
        }
    }
    gbu.Stop();

    std::printf("PASS: CSRI byte-identical parity (%zu cases + bottom-up RGB32)\n", countof(kCases));
    return true;
}

bool TestEmbeddedMkvAssWithFontAndPng(const LoadedDll& dll, const std::wstring& casesDir, const std::wstring& fontPath)
{
    const int w = 640, h = 360;
    const size_t frameBytes = static_cast<size_t>(w) * h * 4;

    std::vector<BYTE> fontBytes;
    if (!ReadFileBytes(fontPath, fontBytes)) {
        std::printf("FAIL: cannot read test font %ls\n", fontPath.c_str());
        return false;
    }
    std::vector<BYTE> pngBytes;
    if (!ReadFileBytes(casesDir + L"\\tex.png", pngBytes)) {
        std::printf("FAIL: cannot read tex.png from casesDir\n");
        return false;
    }

    const std::string header =
        "[Script Info]\r\n"
        "ScriptType: v4.00+\r\n"
        "PlayResX: 640\r\n"
        "PlayResY: 360\r\n"
        "\r\n"
        "[V4+ Styles]\r\n"
        "Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, "
        "Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, "
        "Alignment, MarginL, MarginR, MarginV, Encoding\r\n"
        "Style: Default,VSFMTest,48,&H00FFFFFF,&H000000FF,&H00000000,&H00000000,0,0,0,0,100,100,0,0,1,0,0,7,0,0,0,1\r\n"
        "\r\n"
        "[Events]\r\n"
        "Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text\r\n";

    std::vector<TestResource> res;
    res.push_back({L"VSFMTest-Regular.ttf", L"application/x-truetype-font", fontBytes});
    res.push_back({L"mkv_quad.png", L"image/png", pngBytes});

    CMediaType videoMt = MakeVideoMediaType(MEDIASUBTYPE_RGB32, w, -h, 32, BI_RGB, frameBytes);
    CMediaType subMt = MakeSubtitleMediaType(vsfm_guid::MEDIASUBTYPE_ASS, "eng", L"MKV ASS",
                                             header.data(), header.size());

    GraphHarness g;
    if (!g.Build(dll, videoMt, &subMt, std::move(res)) || !g.Start()) {
        std::printf("FAIL: build/start embedded ASS graph\n");
        return false;
    }

    const std::string pkt1 = "0,0,Default,,0,0,0,,{\\an7\\pos(100,100)\\1img(mkv_quad.png)\\p1}m 0 0 l 128 0 128 128 0 128";
    const std::string pkt2 = "1,0,Default,,0,0,0,,{\\an7\\pos(300,120)}Hello";
    if (FAILED(g.subSrc->OutPin()->DeliverPacket(pkt1.data(), pkt1.size(), 0, 20000000LL))
        || FAILED(g.subSrc->OutPin()->DeliverPacket(pkt2.data(), pkt2.size(), 0, 20000000LL))) {
        std::printf("FAIL: DeliverPacket embedded ASS\n");
        g.Stop();
        return false;
    }

    std::vector<BYTE> blackIn(frameBytes, 0);
    if (FAILED(g.src->OutPin()->DeliverFrame(blackIn.data(), frameBytes, 10000000LL, 10400000LL))) {
        std::printf("FAIL: DeliverFrame embedded ASS\n");
        g.Stop();
        return false;
    }

    const auto& got = g.sink->InPin()->LastFrame();
    size_t imgNonZero = 0, txtNonZero = 0;
    for (int y = 100; y < 228; y++) {
        for (int x = 100; x < 228; x++) {
            const BYTE* p = got.data() + (y * w + x) * 4;
            if (p[0] || p[1] || p[2]) imgNonZero++;
        }
    }
    for (int y = 110; y < 220; y++) {
        for (int x = 290; x < 550; x++) {
            const BYTE* p = got.data() + (y * w + x) * 4;
            if (p[0] || p[1] || p[2]) txtNonZero++;
        }
    }
    g.Stop();

    if (imgNonZero < 1000 || txtNonZero < 50) {
        std::printf("FAIL: embedded MKV ASS rendered too few pixels (img=%zu, txt=%zu)\n", imgNonZero, txtNonZero);
        return false;
    }

    std::printf("PASS: embedded MKV ASS + IDSMResourceBag PNG & font (img=%zu, txt=%zu px)\n", imgNonZero, txtNonZero);
    return true;
}

bool TestVobSubFileAndStream(const LoadedDll& dll, const std::wstring& vobsubDir)
{
    const int w = 720, h = 480;
    const size_t frameBytes = static_cast<size_t>(w) * h * 4;
    CMediaType videoMt = MakeVideoMediaType(MEDIASUBTYPE_RGB32, w, -h, 32, BI_RGB, frameBytes);

    GraphHarness g;
    if (!g.Build(dll, videoMt) || !g.Start()) {
        std::printf("FAIL: build/start VobSub file graph\n");
        return false;
    }

    std::wstring idxPath = vobsubDir + L"\\test.idx";
    if (FAILED(g.dvs->put_FileName(const_cast<LPWSTR>(idxPath.c_str())))) {
        std::printf("FAIL: put_FileName(test.idx)\n");
        g.Stop();
        return false;
    }

    int langs = 0;
    if (FAILED(g.dvs->get_LanguageCount(&langs)) || langs != 2) {
        std::printf("FAIL: VobSub get_LanguageCount=%d, want 2\n", langs);
        g.Stop();
        return false;
    }

    std::vector<BYTE> blackIn(frameBytes, 0);
    auto countBoxPixels = [&](int x0, int y0, int x1, int y1) -> size_t {
        const auto& frame = g.sink->InPin()->LastFrame();
        size_t n = 0;
        for (int y = y0; y < y1; y++) {
            for (int x = x0; x < x1; x++) {
                const BYTE* p = frame.data() + (y * w + x) * 4;
                if (p[0] || p[1] || p[2]) n++;
            }
        }
        return n;
    };

    // Track 0 ("en"): box at (100,380)-(200,420) at t=1.5s
    g.dvs->put_SelectedLanguage(0);
    g.src->OutPin()->DeliverFrame(blackIn.data(), frameBytes, 15000000LL, 15400000LL);
    size_t track0Px = countBoxPixels(100, 380, 200, 420);
    if (track0Px < 1000) {
        std::printf("FAIL: VobSub track 0 rendered %zu px\n", track0Px);
        g.Stop();
        return false;
    }

    // Track 1 ("ja"): box at (400,100)-(480,130) at t=1.5s
    g.dvs->put_SelectedLanguage(1);
    g.src->OutPin()->DeliverFrame(blackIn.data(), frameBytes, 15000000LL, 15400000LL);
    size_t track1Px = countBoxPixels(400, 100, 480, 130);
    if (track1Px < 1000) {
        std::printf("FAIL: VobSub track 1 rendered %zu px\n", track1Px);
        g.Stop();
        return false;
    }

    // Delay +5000 ms shifts 1..3s subpicture to 6..8s -> invisible at 1.5s, visible at 6.5s
    g.dvs->put_SubtitleTiming(5000, 1000, 1000);
    g.src->OutPin()->DeliverFrame(blackIn.data(), frameBytes, 15000000LL, 15400000LL);
    if (countBoxPixels(400, 100, 480, 130) != 0) {
        std::printf("FAIL: VobSub delay +5000ms still visible at 1.5s\n");
        g.Stop();
        return false;
    }
    g.src->OutPin()->DeliverFrame(blackIn.data(), frameBytes, 65000000LL, 65400000LL);
    if (countBoxPixels(400, 100, 480, 130) < 1000) {
        std::printf("FAIL: VobSub delay +5000ms not visible at 6.5s\n");
        g.Stop();
        return false;
    }

    // Hide subtitles toggle
    g.dvs->put_HideSubtitles(true);
    g.src->OutPin()->DeliverFrame(blackIn.data(), frameBytes, 65000000LL, 65400000LL);
    if (countBoxPixels(0, 0, w, h) != 0) {
        std::printf("FAIL: VobSub put_HideSubtitles(true) still drew pixels\n");
        g.Stop();
        return false;
    }
    g.Stop();

    // Embedded VobSub stream (MEDIASUBTYPE_VOBSUB) using idx header + SPU packet extracted from test.sub
    std::vector<BYTE> idxBytes, subBytes;
    if (!ReadFileBytes(idxPath, idxBytes) || !ReadFileBytes(vobsubDir + L"\\test.sub", subBytes) || subBytes.size() < 2048) {
        std::printf("FAIL: cannot read test.idx / test.sub for embedded VobSub test\n");
        return false;
    }
    // Extract track 0 SPU packet from first 2048-byte MPEG-PS pack (offset 0x18 + pes_header_data_len)
    const size_t pesHdrLen = subBytes[0x16];
    const size_t spuOff = 0x18 + pesHdrLen;
    const size_t spuSize = (static_cast<size_t>(subBytes[spuOff]) << 8) | subBytes[spuOff + 1];
    if (spuOff + spuSize > 2048 || spuSize <= 4) {
        std::printf("FAIL: malformed test.sub sector\n");
        return false;
    }

    CMediaType vobMt = MakeSubtitleMediaType(vsfm_guid::MEDIASUBTYPE_VOBSUB, "eng", L"Embedded VobSub",
                                             idxBytes.data(), idxBytes.size());
    GraphHarness gv;
    if (!gv.Build(dll, videoMt, &vobMt) || !gv.Start()) {
        std::printf("FAIL: build/start embedded VobSub graph\n");
        return false;
    }
    if (FAILED(gv.subSrc->OutPin()->DeliverPacket(subBytes.data() + spuOff, spuSize, 10000000LL, 30000000LL))
        || FAILED(gv.src->OutPin()->DeliverFrame(blackIn.data(), frameBytes, 15000000LL, 15400000LL))) {
        std::printf("FAIL: deliver embedded VobSub packet/frame\n");
        gv.Stop();
        return false;
    }
    const auto& embFrame = gv.sink->InPin()->LastFrame();
    size_t embPx = 0;
    for (int y = 380; y < 420; y++) {
        for (int x = 100; x < 200; x++) {
            const BYTE* p = embFrame.data() + (y * w + x) * 4;
            if (p[0] || p[1] || p[2]) embPx++;
        }
    }
    gv.Stop();
    if (embPx < 1000) {
        std::printf("FAIL: embedded VobSub stream rendered %zu px\n", embPx);
        return false;
    }

    std::printf("PASS: VobSub file (tracks, delay, hide) + embedded MEDIASUBTYPE_VOBSUB (%zu px)\n", embPx);
    return true;
}

bool TestNv12AndP010Smoke(const LoadedDll& dll, const std::wstring& casesDir)
{
    const int w = 640, h = 360;
    std::wstring script = casesDir + L"\\img_path.ass";

    // NV12: Y plane w*h + interleaved UV plane w*(h/2)
    {
        const size_t nv12Size = static_cast<size_t>(w) * h * 3 / 2;
        CMediaType mt = MakeVideoMediaType(vsfm_guid::MEDIASUBTYPE_NV12, w, h, 12, '21VN', nv12Size);
        GraphHarness g;
        if (!g.Build(dll, mt) || !g.Start()) {
            std::printf("FAIL: build/start NV12 graph\n");
            return false;
        }
        // Verify GetMediaType prioritizes matching input subtype (NV12) first.
        ComPtr<IPin> dvsOut = FindFilterPin(g.dvsFilter.Get(), PINDIR_OUTPUT, 0);
        ComPtr<IEnumMediaTypes> em;
        AM_MEDIA_TYPE* firstMt = nullptr;
        if (!dvsOut || FAILED(dvsOut->EnumMediaTypes(&em)) || !em || em->Next(1, &firstMt, nullptr) != S_OK || !firstMt) {
            std::printf("FAIL: NV12 EnumMediaTypes returned no preferred output type\n");
            g.Stop();
            return false;
        }
        const bool firstIsNv12 = (firstMt->subtype == vsfm_guid::MEDIASUBTYPE_NV12 && firstMt->lSampleSize == nv12Size);
        DeleteMediaType(firstMt);
        if (!firstIsNv12) {
            std::printf("FAIL: NV12 input did not prioritize NV12 output with full lSampleSize\n");
            g.Stop();
            return false;
        }

        g.dvs->put_FileName(const_cast<LPWSTR>(script.c_str()));
        std::vector<BYTE> frameIn(nv12Size);
        std::memset(frameIn.data(), 0x10, static_cast<size_t>(w) * h);
        std::memset(frameIn.data() + static_cast<size_t>(w) * h, 0x80, static_cast<size_t>(w) * (h / 2));
        if (FAILED(g.src->OutPin()->DeliverFrame(frameIn.data(), nv12Size, 10000000LL, 10400000LL))) {
            std::printf("FAIL: DeliverFrame NV12\n");
            g.Stop();
            return false;
        }
        const auto& out = g.sink->InPin()->LastFrame();
        size_t yChanged = 0, uvChanged = 0;
        for (size_t i = 0; i < static_cast<size_t>(w) * h; i++)
            if (out[i] != 0x10) yChanged++;
        for (size_t i = static_cast<size_t>(w) * h; i < nv12Size; i++)
            if (out[i] != 0x80) uvChanged++;
        g.Stop();
        if (yChanged < 1000 || uvChanged < 500) {
            std::printf("FAIL: NV12 render delta too small (Y=%zu, UV=%zu)\n", yChanged, uvChanged);
            return false;
        }
    }

    // P010: Y plane w*h*2 + interleaved UV plane w*(h/2)*2
    {
        const size_t p010Size = static_cast<size_t>(w) * h * 3;
        CMediaType mt = MakeVideoMediaType(vsfm_guid::MEDIASUBTYPE_P010, w, h, 24, '010P', p010Size);
        GraphHarness g;
        if (!g.Build(dll, mt) || !g.Start()) {
            std::printf("FAIL: build/start P010 graph\n");
            return false;
        }
        // Verify GetMediaType prioritizes matching input subtype (P010) first.
        ComPtr<IPin> dvsOut = FindFilterPin(g.dvsFilter.Get(), PINDIR_OUTPUT, 0);
        ComPtr<IEnumMediaTypes> em;
        AM_MEDIA_TYPE* firstMt = nullptr;
        if (!dvsOut || FAILED(dvsOut->EnumMediaTypes(&em)) || !em || em->Next(1, &firstMt, nullptr) != S_OK || !firstMt) {
            std::printf("FAIL: P010 EnumMediaTypes returned no preferred output type\n");
            g.Stop();
            return false;
        }
        const bool firstIsP010 = (firstMt->subtype == vsfm_guid::MEDIASUBTYPE_P010 && firstMt->lSampleSize == p010Size);
        DeleteMediaType(firstMt);
        if (!firstIsP010) {
            std::printf("FAIL: P010 input did not prioritize P010 output with full lSampleSize\n");
            g.Stop();
            return false;
        }

        g.dvs->put_FileName(const_cast<LPWSTR>(script.c_str()));
        std::vector<BYTE> frameIn(p010Size, 0);
        WORD* yPtr = reinterpret_cast<WORD*>(frameIn.data());
        for (int i = 0; i < w * h; i++) yPtr[i] = 0x1000;
        WORD* uvPtr = reinterpret_cast<WORD*>(frameIn.data() + static_cast<size_t>(w) * h * 2);
        for (int i = 0; i < w * (h / 2); i++) uvPtr[i] = 0x8000;

        if (FAILED(g.src->OutPin()->DeliverFrame(frameIn.data(), p010Size, 10000000LL, 10400000LL))) {
            std::printf("FAIL: DeliverFrame P010\n");
            g.Stop();
            return false;
        }
        const auto& out = g.sink->InPin()->LastFrame();
        const WORD* outY = reinterpret_cast<const WORD*>(out.data());
        const WORD* outUV = reinterpret_cast<const WORD*>(out.data() + static_cast<size_t>(w) * h * 2);
        size_t yChanged = 0, uvChanged = 0;
        for (int i = 0; i < w * h; i++)
            if (outY[i] != 0x1000) yChanged++;
        for (int i = 0; i < w * (h / 2); i++)
            if (outUV[i] != 0x8000) uvChanged++;
        g.Stop();
        if (yChanged < 1000 || uvChanged < 500) {
            std::printf("FAIL: P010 render delta too small (Y=%zu, UV=%zu)\n", yChanged, uvChanged);
            return false;
        }
    }

    // NV12 -> YUY2 & NV12 -> RGB32 (EVR/VMR fallback when renderer rejects NV12)
    {
        const size_t nv12Size = static_cast<size_t>(w) * h * 3 / 2;
        CMediaType mtIn = MakeVideoMediaType(vsfm_guid::MEDIASUBTYPE_NV12, w, h, 12, '21VN', nv12Size);
        std::vector<BYTE> frameIn(nv12Size);
        std::memset(frameIn.data(), 0x10, static_cast<size_t>(w) * h);
        std::memset(frameIn.data() + static_cast<size_t>(w) * h, 0x80, static_cast<size_t>(w) * (h / 2));

        CMediaType mtYuy2 = MakeVideoMediaType(MEDIASUBTYPE_YUY2, w, h, 16, '2YUY', static_cast<size_t>(w) * h * 2);
        GraphHarness gy;
        if (!gy.Build(dll, mtIn, nullptr, {}, &mtYuy2) || !gy.Start()) {
            std::printf("FAIL: build/start NV12->YUY2 graph\n");
            return false;
        }
        gy.dvs->put_FileName(const_cast<LPWSTR>(script.c_str()));
        if (FAILED(gy.src->OutPin()->DeliverFrame(frameIn.data(), nv12Size, 10000000LL, 10400000LL))) {
            std::printf("FAIL: DeliverFrame NV12->YUY2\n");
            gy.Stop();
            return false;
        }
        const auto& outYuy2 = gy.sink->InPin()->LastFrame();
        size_t yuy2Changed = 0;
        for (size_t i = 0; i + 1 < outYuy2.size(); i += 2)
            if (outYuy2[i] != 0x10 || outYuy2[i + 1] != 0x80) yuy2Changed++;
        gy.Stop();
        if (outYuy2.size() != static_cast<size_t>(w) * h * 2 || yuy2Changed < 1000) {
            std::printf("FAIL: NV12->YUY2 delta too small (%zu, len=%zu)\n", yuy2Changed, outYuy2.size());
            return false;
        }

        CMediaType mtRgb = MakeVideoMediaType(MEDIASUBTYPE_RGB32, w, h, 32, BI_RGB, static_cast<size_t>(w) * h * 4);
        GraphHarness gr;
        if (!gr.Build(dll, mtIn, nullptr, {}, &mtRgb) || !gr.Start()) {
            std::printf("FAIL: build/start NV12->RGB32 graph\n");
            return false;
        }
        gr.dvs->put_FileName(const_cast<LPWSTR>(script.c_str()));
        // Put a bright top-only marker band in NV12 rows 0..3; bottom-up RGB32 must place it in the last 4 DIB rows.
        std::vector<BYTE> markerNv12 = frameIn;
        std::memset(markerNv12.data(), 0xEB, static_cast<size_t>(w) * 4);
        if (FAILED(gr.src->OutPin()->DeliverFrame(markerNv12.data(), nv12Size, 10000000LL, 10400000LL))) {
            std::printf("FAIL: DeliverFrame NV12->RGB32\n");
            gr.Stop();
            return false;
        }
        const auto& outRgb = gr.sink->InPin()->LastFrame();
        size_t rgbChanged = 0;
        for (size_t i = 0; i + 3 < outRgb.size(); i += 4)
            if (outRgb[i] || outRgb[i + 1] || outRgb[i + 2]) rgbChanged++;
        const size_t topRowOff = 0;
        const size_t botRowOff = static_cast<size_t>(h - 1) * w * 4;
        const bool botBright = outRgb.size() == static_cast<size_t>(w) * h * 4
            && outRgb[botRowOff] > 200 && outRgb[botRowOff + 1] > 200 && outRgb[botRowOff + 2] > 200;
        const bool topDark = outRgb.size() == static_cast<size_t>(w) * h * 4
            && outRgb[topRowOff] < 30 && outRgb[topRowOff + 1] < 30 && outRgb[topRowOff + 2] < 30;
        gr.Stop();
        if (outRgb.size() != static_cast<size_t>(w) * h * 4 || rgbChanged < 1000 || !botBright || !topDark) {
            std::printf("FAIL: NV12->RGB32 check failed (delta=%zu, len=%zu, botBright=%d, topDark=%d)\n",
                        rgbChanged, outRgb.size(), botBright ? 1 : 0, topDark ? 1 : 0);
            return false;
        }

        // Also cover NV12 -> YV12 planar deinterleaving.
        CMediaType mtYv12 = MakeVideoMediaType(MEDIASUBTYPE_YV12, w, h, 12, '21VY', nv12Size);
        GraphHarness gv;
        if (!gv.Build(dll, mtIn, nullptr, {}, &mtYv12) || !gv.Start()) {
            std::printf("FAIL: build/start NV12->YV12 graph\n");
            return false;
        }
        gv.dvs->put_FileName(const_cast<LPWSTR>(script.c_str()));
        if (FAILED(gv.src->OutPin()->DeliverFrame(frameIn.data(), nv12Size, 10000000LL, 10400000LL))) {
            std::printf("FAIL: DeliverFrame NV12->YV12\n");
            gv.Stop();
            return false;
        }
        const auto& outYv12 = gv.sink->InPin()->LastFrame();
        size_t yv12Changed = 0;
        for (size_t i = 0; i < static_cast<size_t>(w) * h && i < outYv12.size(); i++)
            if (outYv12[i] != 0x10) yv12Changed++;
        gv.Stop();
        if (outYv12.size() != nv12Size || yv12Changed < 1000) {
            std::printf("FAIL: NV12->YV12 delta too small (%zu, len=%zu)\n", yv12Changed, outYv12.size());
            return false;
        }
    }

    // P010 -> YUY2 & P010 -> RGB32 fallback
    {
        const size_t p010Size = static_cast<size_t>(w) * h * 3;
        CMediaType mtIn = MakeVideoMediaType(vsfm_guid::MEDIASUBTYPE_P010, w, h, 24, '010P', p010Size);
        std::vector<BYTE> frameIn(p010Size, 0);
        WORD* yPtr = reinterpret_cast<WORD*>(frameIn.data());
        for (int i = 0; i < w * h; i++) yPtr[i] = 0x1000;
        WORD* uvPtr = reinterpret_cast<WORD*>(frameIn.data() + static_cast<size_t>(w) * h * 2);
        for (int i = 0; i < w * (h / 2); i++) uvPtr[i] = 0x8000;

        CMediaType mtYuy2 = MakeVideoMediaType(MEDIASUBTYPE_YUY2, w, h, 16, '2YUY', static_cast<size_t>(w) * h * 2);
        GraphHarness gy;
        if (!gy.Build(dll, mtIn, nullptr, {}, &mtYuy2) || !gy.Start()) {
            std::printf("FAIL: build/start P010->YUY2 graph\n");
            return false;
        }
        gy.dvs->put_FileName(const_cast<LPWSTR>(script.c_str()));
        if (FAILED(gy.src->OutPin()->DeliverFrame(frameIn.data(), p010Size, 10000000LL, 10400000LL))) {
            std::printf("FAIL: DeliverFrame P010->YUY2\n");
            gy.Stop();
            return false;
        }
        const auto& outYuy2 = gy.sink->InPin()->LastFrame();
        size_t yuy2Changed = 0;
        for (size_t i = 0; i + 1 < outYuy2.size(); i += 2)
            if (outYuy2[i] != 0x10 || outYuy2[i + 1] != 0x80) yuy2Changed++;
        gy.Stop();
        if (outYuy2.size() != static_cast<size_t>(w) * h * 2 || yuy2Changed < 1000) {
            std::printf("FAIL: P010->YUY2 delta too small (%zu, len=%zu)\n", yuy2Changed, outYuy2.size());
            return false;
        }

        CMediaType mtRgb = MakeVideoMediaType(MEDIASUBTYPE_RGB32, w, h, 32, BI_RGB, static_cast<size_t>(w) * h * 4);
        GraphHarness gr;
        if (!gr.Build(dll, mtIn, nullptr, {}, &mtRgb) || !gr.Start()) {
            std::printf("FAIL: build/start P010->RGB32 graph\n");
            return false;
        }
        gr.dvs->put_FileName(const_cast<LPWSTR>(script.c_str()));
        if (FAILED(gr.src->OutPin()->DeliverFrame(frameIn.data(), p010Size, 10000000LL, 10400000LL))) {
            std::printf("FAIL: DeliverFrame P010->RGB32\n");
            gr.Stop();
            return false;
        }
        const auto& outRgb = gr.sink->InPin()->LastFrame();
        size_t rgbChanged = 0;
        for (size_t i = 0; i + 3 < outRgb.size(); i += 4)
            if (outRgb[i] || outRgb[i + 1] || outRgb[i + 2]) rgbChanged++;
        gr.Stop();
        if (outRgb.size() != static_cast<size_t>(w) * h * 4 || rgbChanged < 1000) {
            std::printf("FAIL: P010->RGB32 delta too small (%zu, len=%zu)\n", rgbChanged, outRgb.size());
            return false;
        }
    }

    std::printf("PASS: NV12 & P010 video format smoke (pass-through + YUY2/RGB32 conversion)\n");
    return true;
}

} // namespace

int wmain(int argc, wchar_t** argv)
{
    if (argc < 5) {
        std::printf("usage: dshow_parity_test <vsfiltermod.dll> <csri-cases-dir> <vobsub-dir> <font.ttf>\n");
        return 2;
    }

    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) {
        std::printf("FAIL: CoInitializeEx\n");
        return 1;
    }

    LoadedDll dll;
    if (!dll.Load(argv[1])) {
        std::printf("FAIL: cannot load %ls (err=%lu)\n", argv[1], GetLastError());
        CoUninitialize();
        return 1;
    }

    // Preserve host ExtendPicture registry settings across the test run.
    struct ExtendPictureGuard {
        ComPtr<IDirectVobSub> dvs;
        bool saved = false;
        int hor = 0, ver = 0, resx2 = 2, minw = 384, minh = 288;
        explicit ExtendPictureGuard(const LoadedDll& d)
        {
            ComPtr<IBaseFilter> f;
            if (SUCCEEDED(d.CreateObject(CLSID_DirectVobSubFilter, f)) && f) {
                dvs = f.As<IDirectVobSub>();
                if (dvs && SUCCEEDED(dvs->get_ExtendPicture(&hor, &ver, &resx2, &minw, &minh)))
                    saved = true;
            }
        }
        ~ExtendPictureGuard()
        {
            if (saved && dvs)
                dvs->put_ExtendPicture(hor, ver, resx2, minw, minh);
        }
    } regGuard(dll);

    bool ok = true;
    ok = TestComRegistrationAndInterfaces(dll) && ok;
    ok = TestCsriByteParity(dll, argv[2]) && ok;
    ok = TestEmbeddedMkvAssWithFontAndPng(dll, argv[2], argv[4]) && ok;
    ok = TestVobSubFileAndStream(dll, argv[3]) && ok;
    ok = TestNv12AndP010Smoke(dll, argv[2]) && ok;

    CoUninitialize();
    return ok ? 0 : 1;
}
