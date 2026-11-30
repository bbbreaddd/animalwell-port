#include "animalwell/presentation_queries.hpp"
#include <bit>
#include <climits>
#include <cmath>

namespace animalwell {
namespace {
std::int32_t truncate(float value) {
    if(!(value>=-2147483648.0f && value<2147483648.0f))return INT_MIN;
    return static_cast<std::int32_t>(value);
}
std::int32_t multiply(std::int32_t value,std::uint32_t factor) {
    return std::bit_cast<std::int32_t>(std::uint32_t(value)*factor);
}
}
void presentation_viewport(PresentationSize drawable,PresentationSize& position,PresentationSize& size) {
    const float width=static_cast<float>(drawable.x),height=static_cast<float>(drawable.y);
    float output_width,output_height;
    if(1.77777779102325439453125f*height>width) {
        const auto scale=truncate(0.00312500004656612873077392578125f*width);
        output_width=static_cast<float>(multiply(scale,320));
        output_height=0.5625f*output_width;
    } else {
        const auto scale=truncate(0.0055555556900799274444580078125f*height);
        output_height=static_cast<float>(multiply(scale,180));
        output_width=1.77777779102325439453125f*output_height;
    }
    position.x=truncate(std::floor((width-output_width)*0.5f));
    position.y=truncate(std::floor((height-output_height)*0.5f));
    size.x=truncate(output_width);
    size.y=truncate(output_height);
}
}
