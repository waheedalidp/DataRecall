#include "image_decode.hpp"

#ifdef DATARECALL_WIC
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <wrl/client.h>
#elif defined(DATARECALL_PNG_JPEG)
#include <csetjmp>
#include <cstdio>
#include <memory>
#include <jpeglib.h>
#include <png.h>
#endif

namespace datarecall::detail {

#ifdef DATARECALL_WIC
namespace {

class ComScope {
public:
    ComScope() : status(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
    ~ComScope()
    {
        if (SUCCEEDED(status)) {
            CoUninitialize();
        }
    }

    HRESULT status;
};

}  // namespace

std::vector<unsigned char> decodeRgba(const std::vector<unsigned char>& encoded, ImageFormat format,
                                      unsigned width, unsigned height)
{
    using Microsoft::WRL::ComPtr;
    const ComScope apartment;
    if (FAILED(apartment.status) && apartment.status != RPC_E_CHANGED_MODE) {
        return {};
    }

    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(factory.GetAddressOf())))) {
        return {};
    }
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(encoded.data(), static_cast<UINT>(encoded.size())));
    ComPtr<IWICBitmapDecoder> decoder;
    const auto& container = format == ImageFormat::png ? GUID_ContainerFormatPng : GUID_ContainerFormatJpeg;
    if (!stream || FAILED(factory->CreateDecoder(container, &GUID_VendorMicrosoft,
                                                  decoder.GetAddressOf())) ||
        FAILED(decoder->Initialize(stream.Get(), WICDecodeMetadataCacheOnDemand))) {
        return {};
    }

    ComPtr<IWICBitmapFrameDecode> frame;
    UINT actualWidth = 0;
    UINT actualHeight = 0;
    if (FAILED(decoder->GetFrame(0, frame.GetAddressOf())) ||
        FAILED(frame->GetSize(&actualWidth, &actualHeight)) ||
        actualWidth != width || actualHeight != height) {
        return {};
    }
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(factory->CreateFormatConverter(converter.GetAddressOf())) ||
        FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA,
                                     WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        return {};
    }

    std::vector<unsigned char> output(static_cast<std::size_t>(width) * height * 4);
    if (FAILED(converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(output.size()),
                                     output.data()))) {
        return {};
    }
    return output;
}

#elif defined(DATARECALL_PNG_JPEG)
namespace {

class PngImage {
public:
    PngImage() { value.version = PNG_IMAGE_VERSION; }
    ~PngImage() { png_image_free(&value); }
    png_image value{};
};

struct JpegErrors {
    jpeg_error_mgr base;
    std::jmp_buf target;
};

void jpegFailure(j_common_ptr info)
{
    auto* errors = reinterpret_cast<JpegErrors*>(info->err);
    std::longjmp(errors->target, 1);
}

void jpegMessage(j_common_ptr info, int severity)
{
    if (severity < 0) {
        jpegFailure(info);
    }
}

// Keep all objects with C++ destructors outside the C decoder's longjmp scope.
bool jpegPixels(jpeg_decompress_struct* decoder, JpegErrors* errors,
                const std::vector<unsigned char>& encoded, unsigned width,
                unsigned height, unsigned char* rgb)
{
    decoder->err = jpeg_std_error(&errors->base);
    errors->base.error_exit = jpegFailure;
    errors->base.emit_message = jpegMessage;
    if (setjmp(errors->target)) {
        jpeg_destroy_decompress(decoder);
        return false;
    }

    jpeg_create_decompress(decoder);
    jpeg_mem_src(decoder, encoded.data(), static_cast<unsigned long>(encoded.size()));
    if (jpeg_read_header(decoder, TRUE) != JPEG_HEADER_OK ||
        decoder->image_width != width || decoder->image_height != height) {
        jpeg_destroy_decompress(decoder);
        return false;
    }
    decoder->out_color_space = JCS_RGB;
    if (!jpeg_start_decompress(decoder) || decoder->output_components != 3 ||
        decoder->output_width != width || decoder->output_height != height) {
        jpeg_destroy_decompress(decoder);
        return false;
    }
    while (decoder->output_scanline < decoder->output_height) {
        auto* row = rgb + static_cast<std::size_t>(decoder->output_scanline) * width * 3;
        if (jpeg_read_scanlines(decoder, &row, 1) != 1) {
            jpeg_destroy_decompress(decoder);
            return false;
        }
    }
    const bool complete = jpeg_finish_decompress(decoder) != 0;
    jpeg_destroy_decompress(decoder);
    return complete;
}

}  // namespace

std::vector<unsigned char> decodeRgba(const std::vector<unsigned char>& encoded, ImageFormat format,
                                      unsigned width, unsigned height)
{
    const auto pixels = static_cast<std::size_t>(width) * height;
    if (format == ImageFormat::png) {
        PngImage image;
        if (!png_image_begin_read_from_memory(&image.value, encoded.data(), encoded.size()) ||
            image.value.width != width || image.value.height != height) {
            return {};
        }
        image.value.format = PNG_FORMAT_RGBA;
        std::vector<unsigned char> rgba(pixels * 4);
        if (!png_image_finish_read(&image.value, nullptr, rgba.data(), 0, nullptr)) {
            return {};
        }
        return rgba;
    }

    std::vector<unsigned char> rgb(pixels * 3);
    auto decoder = std::make_unique<jpeg_decompress_struct>();
    auto errors = std::make_unique<JpegErrors>();
    if (!jpegPixels(decoder.get(), errors.get(), encoded, width, height, rgb.data())) {
        return {};
    }
    std::vector<unsigned char> rgba(pixels * 4, 255);
    for (std::size_t index = 0; index < pixels; ++index) {
        for (std::size_t channel = 0; channel < 3; ++channel) {
            rgba[index * 4 + channel] = rgb[index * 3 + channel];
        }
    }
    return rgba;
}

#else

std::vector<unsigned char> decodeRgba(const std::vector<unsigned char>&, ImageFormat,
                                      unsigned, unsigned)
{
    return {};
}

#endif

}  // namespace datarecall::detail
