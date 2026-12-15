#include "service/image_wic.h"

#if defined(_WIN32)
#  ifndef _WIN32_WINNT
#    define _WIN32_WINNT 0x0A00
#  endif
#  ifndef COBJMACROS
#    define COBJMACROS
#  endif
#  include <windows.h>
#  include <objbase.h>
#  include <wincodec.h>
#  include <stdlib.h>
#  include <string.h>

static int wic_begin(void) {
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    return (hr == S_OK || hr == S_FALSE) ? 1 : 0;
}

static void wic_end(int initialized) {
    if (initialized) CoUninitialize();
}

static IWICImagingFactory *wic_factory(void) {
    IWICImagingFactory *factory = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                                  &IID_IWICImagingFactory, (void **)&factory);
    return SUCCEEDED(hr) ? factory : NULL;
}

static IWICBitmapFrameDecode *wic_frame(IWICImagingFactory *factory, const unsigned char *bytes,
                                        size_t len, IWICStream **stream_out,
                                        IWICBitmapDecoder **decoder_out) {
    IWICStream *stream = NULL;
    IWICBitmapDecoder *decoder = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    HRESULT hr;

    *stream_out = NULL;
    *decoder_out = NULL;
    if (!factory || !bytes || len == 0 || len > 0xFFFFFFFFu) return NULL;
    hr = IWICImagingFactory_CreateStream(factory, &stream);
    if (FAILED(hr) || !stream) return NULL;
    hr = IWICStream_InitializeFromMemory(stream, (BYTE *)bytes, (DWORD)len);
    if (FAILED(hr)) {
        IWICStream_Release(stream);
        return NULL;
    }
    hr = IWICImagingFactory_CreateDecoderFromStream(factory, (IStream *)stream, NULL,
                                                    WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr) || !decoder) {
        IWICStream_Release(stream);
        return NULL;
    }
    hr = IWICBitmapDecoder_GetFrame(decoder, 0, &frame);
    if (FAILED(hr) || !frame) {
        IWICBitmapDecoder_Release(decoder);
        IWICStream_Release(stream);
        return NULL;
    }
    *stream_out = stream;
    *decoder_out = decoder;
    return frame;
}

int yamd_wic_probe(const unsigned char *bytes, size_t len, double *width, double *height) {
    int com = wic_begin();
    IWICImagingFactory *factory = wic_factory();
    IWICStream *stream = NULL;
    IWICBitmapDecoder *decoder = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    UINT w = 0, h = 0;
    HRESULT hr = E_FAIL;
    int ok = 0;

    if (factory) frame = wic_frame(factory, bytes, len, &stream, &decoder);
    if (frame) {
        hr = IWICBitmapSource_GetSize((IWICBitmapSource *)frame, &w, &h);
        if (SUCCEEDED(hr) && w > 0 && h > 0) {
            if (width) *width = (double)w;
            if (height) *height = (double)h;
            ok = 1;
        }
        IWICBitmapFrameDecode_Release(frame);
    }
    if (decoder) IWICBitmapDecoder_Release(decoder);
    if (stream) IWICStream_Release(stream);
    if (factory) IWICImagingFactory_Release(factory);
    wic_end(com);
    return ok;
}

yamd_image *yamd_wic_decode(const unsigned char *bytes, size_t len) {
    int com = wic_begin();
    IWICImagingFactory *factory = wic_factory();
    IWICStream *stream = NULL;
    IWICBitmapDecoder *decoder = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICFormatConverter *converter = NULL;
    yamd_image *out = NULL;
    UINT w = 0, h = 0;

    if (factory) frame = wic_frame(factory, bytes, len, &stream, &decoder);
    if (frame) {
        if (SUCCEEDED(IWICBitmapSource_GetSize((IWICBitmapSource *)frame, &w, &h)) && w > 0 &&
            h > 0 && (double)w * (double)h <= 64.0 * 1024.0 * 1024.0 &&
            SUCCEEDED(IWICImagingFactory_CreateFormatConverter(factory, &converter)) &&
            converter) {
            WICPixelFormatGUID format = GUID_WICPixelFormat32bppRGBA;
            if (SUCCEEDED(IWICFormatConverter_Initialize(
                    converter, (IWICBitmapSource *)frame, &format, WICBitmapDitherTypeNone, NULL,
                    0.0, WICBitmapPaletteTypeCustom))) {
                out = (yamd_image *)calloc(1, sizeof *out);
                if (out) {
                    size_t stride = (size_t)w * 4u;
                    out->pixels = (unsigned char *)malloc(stride * (size_t)h);
                    if (out->pixels &&
                        SUCCEEDED(IWICBitmapSource_CopyPixels((IWICBitmapSource *)converter, NULL,
                                                              (UINT)stride, (UINT)(stride * h),
                                                              out->pixels))) {
                        out->width = (uint32_t)w;
                        out->height = (uint32_t)h;
                    } else {
                        free(out->pixels);
                        free(out);
                        out = NULL;
                    }
                }
            }
            IWICFormatConverter_Release(converter);
        }
        IWICBitmapFrameDecode_Release(frame);
    }
    if (decoder) IWICBitmapDecoder_Release(decoder);
    if (stream) IWICStream_Release(stream);
    if (factory) IWICImagingFactory_Release(factory);
    wic_end(com);
    return out;
}
#else
int yamd_wic_probe(const unsigned char *bytes, size_t len, double *width, double *height) {
    (void)bytes;
    (void)len;
    (void)width;
    (void)height;
    return 0;
}

yamd_image *yamd_wic_decode(const unsigned char *bytes, size_t len) {
    (void)bytes;
    (void)len;
    return NULL;
}
#endif
