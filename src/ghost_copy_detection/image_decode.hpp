#pragma once

#include <vector>

namespace datarecall::detail {

enum class ImageFormat { png, jpeg };

std::vector<unsigned char> decodeRgba(const std::vector<unsigned char>& encoded, ImageFormat format,
                                      unsigned width, unsigned height);

}  // namespace datarecall::detail
