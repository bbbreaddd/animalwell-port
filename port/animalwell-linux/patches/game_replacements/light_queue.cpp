#include "animalwell/light_queue.hpp"
#include <bit>
#include <climits>

namespace animalwell {
void queue_light(LightQueues& queues,std::int32_t x,std::int32_t y,std::uint32_t color,
                 std::int32_t radius,std::uint8_t priority,AwRenderOffset translation) noexcept {
    auto& count=priority?queues.priority_count:queues.ordinary_count;
    if (count>15) return;
    const auto alpha=color>>24;
    if (alpha==0 || color==0xff000000u) return;
    const float scale=static_cast<float>(alpha)*0.0039215688593685626983642578125f;
    const auto red=static_cast<std::uint32_t>(static_cast<float>(color&255)*scale);
    const auto green=static_cast<std::uint32_t>(static_cast<float>((color>>8)&255)*scale);
    const auto blue=static_cast<std::uint32_t>(static_cast<float>((color>>16)&255)*scale);
    auto truncated = [](float value) {
        if (!(value>=-2147483648.0f && value<2147483648.0f)) return INT_MIN;
        return static_cast<std::int32_t>(value);
    };
    const auto px=std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(x)+
        static_cast<std::uint32_t>(truncated(translation.x)));
    const auto py=std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(y)+
        static_cast<std::uint32_t>(truncated(translation.y)));
    auto& entries=priority?queues.priority:queues.ordinary;
    entries[count]={px,py,0xff000000u|(blue<<16)|(green<<8)|red,radius};
    ++count;
}
}
