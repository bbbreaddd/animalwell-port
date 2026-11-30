#include "animalwell/frame_update_state.hpp"
#include <bit>
#include <cstring>
namespace animalwell {
namespace {
unsigned char* bytes(void* p) {return static_cast<unsigned char*>(p);}
template<class T> T load(const void* p,std::size_t offset) {
    T value;std::memcpy(&value,static_cast<const unsigned char*>(p)+offset,sizeof value);return value;
}
template<class T> void store(void* p,std::size_t offset,T value) {std::memcpy(bytes(p)+offset,&value,sizeof value);}
float minimum(float a,float b) {return a<b?a:b;}
float maximum(float a,float b) {return a>b?a:b;}
float multiply(float a,float b) {
    // SSE retains the first NaN payload; C++ may commute multiplication.
    const auto first=std::bit_cast<std::uint32_t>(a),second=std::bit_cast<std::uint32_t>(b);
    if((first&0x7fffffff)>0x7f800000)return std::bit_cast<float>(first|0x400000);
    if((second&0x7fffffff)>0x7f800000)return std::bit_cast<float>(second|0x400000);
    if(((first&0x7fffffff)==0 && (second&0x7fffffff)==0x7f800000) ||
       ((second&0x7fffffff)==0 && (first&0x7fffffff)==0x7f800000))return std::bit_cast<float>(0xffc00000u);
    return a*b;
}
}
FrameUpdatePrelude frame_update_prelude(const FrameUpdateStateCallbacks& c,void* initial,
    std::uint8_t* shadow,std::array<std::uint32_t,4> scratch) {
    auto current=[&] {return c.current_scene(c.user);};
    c.set_current_scene(c.user,initial);
    if(load<std::uint8_t>(initial,0x75448)&0x80)store(initial,0x466b74,load<std::uint8_t>(initial,0x75458));
    else {
        const auto input=c.input_context(c.user);const auto value=input.poll(input.user);auto* scene=current();
        store(scene,0x466b74,value);store(scene,0x75458,value);
    }
    const auto sample=c.sample_644c0(c.user);c.apply_6e310(c.user,sample);
    store(initial,0xa845c,std::uint8_t(0));
    c.voice_71510(c.user,load<std::uintptr_t>(current(),0x466bc8),0.0f);
    c.voice_71510(c.user,load<std::uintptr_t>(current(),0x466bd0),0.0f);
    const auto countdown=load<std::int32_t>(initial,0x93614);
    store(initial,0x93614,countdown>0?std::uint32_t(countdown)-1:0u);
    c.current_room(c.user);
    auto* scene=current();
    for(std::size_t i=0;i<0x8958;i+=8) {
        const auto inverted=load<std::uint64_t>(shadow,i);
        for(unsigned j=0;j<8;++j) {
            const auto value=std::uint8_t(~(inverted>>(j*8)));
            if(load<std::uint8_t>(scene,0x93670+i+j)!=value)store(scene,0x93670+i+j,value);
        }
    }
    scene=current();const auto mode=load<std::uint32_t>(scene,0x754cc);
    if(mode>=1&&mode<=5) {
        c.update_mode(c.user,mode,mode==4?bytes(scene)+0x754a8:nullptr);
        if(mode<=3)c.voice_71540(c.user,load<std::uintptr_t>(current(),0x466b90),mode==3?0.0f:0.5f,0.01f);
    }
    constexpr std::array<FrameInputQuery,8> queries{FrameInputQuery::d800,FrameInputQuery::d880,FrameInputQuery::d940,FrameInputQuery::d9c0,FrameInputQuery::d540,FrameInputQuery::d5c0,FrameInputQuery::d640,FrameInputQuery::d6c0};
    for(unsigned i=0;i<8;i+=2) {
        if(c.input_query(c.user,queries[i]))store(initial,0x93614,std::uint32_t(20));
        else if(c.input_query(c.user,queries[i+1])&&load<std::int32_t>(initial,0x93614)<=0)store(initial,0x93614,std::uint32_t(5));
    }
    const auto room=c.current_room(c.user);scene=current();
    store(scene,0x93648,load<std::uint32_t>(scene,0x93648)+1);
    auto tick=load<std::int32_t>(scene,0x9360c);
    if(tick>0)for(unsigned i=0;i<4;++i) {
        if(tick==load<std::int32_t>(scene,0x46b5b0+i*8)) {
            const auto id=load<std::uint32_t>(scene,0x46b5ac+i*8);
            const auto* name=c.achievement_names[id];c.achievement(c.user,id,name);
            if(i!=3) {scene=current();tick=load<std::int32_t>(scene,0x9360c);}
        }
    }
    c.logical_size(c.user,scratch);scene=current();
    store(scene,0x466b78,std::uint64_t(scratch[0])|(std::uint64_t(scratch[1])<<32));
    if(load<std::uint8_t>(scene,0x75448)&0x10) {
        c.reset_9a6c0(c.user,bytes(scene)+0xa8ac8);
        c.reset_9a6c0(c.user,bytes(current())+0xa8b90);
        const auto input=c.input_context(c.user);
        const float y=c.read_9a7e0(c.user,bytes(current())+0xa8b90);
        const float x=c.read_9a7e0(c.user,bytes(current())+0xa8ac8);
        input.position(input.user,x,y);
    }
    if(c.query_1b790(c.user)) {const auto input=c.input_context(c.user);input.position(input.user,0.0f,0.0f);}
    scene=current();const auto voice=load<std::uintptr_t>(scene,0x466c58);auto* control=bytes(scene)+0xa8d78;
    const float level=float(c.read_1016e0(c.user,control))*0x1.0001p-16f;
    const auto audio=c.audio_context(c.user);audio.set_voice(audio.user,voice,level);
    c.reset_9a6c0(c.user,control);
    scene=current();const float value=load<float>(scene,0x46ac74);
    const bool paused=load<std::uint8_t>(scene,0x93608)!=0;
    const float target=paused?0.0f:1.0f;
    const float upper=maximum(value,target),lower=paused?minimum(0.0f,value):minimum(value,1.0f);
    const bool increase=paused?(!(value>0.0f)):(1.0f-value>=0.0f);
    const float adjusted=maximum(minimum(value+(increase?0.05f:-0.05f),upper),lower);
    store(scene,0x46ac74,adjusted);
    const auto bus=c.audio_context(c.user);scene=current();
    bus.set_bus(bus.user,2,multiply(load<float>(scene,0x75450),load<float>(scene,0x46ac74)));
    scene=current();const auto flags=load<std::uint8_t>(scene,0x83589);
    c.update_71b60(c.user,bytes(scene)+0x46ac70,(flags&4)||load<std::int32_t>(scene,0x93644)==8,flags&2,flags&8);
    scene=current();const auto backdrop=c.backdrop(c.user,room);const auto lighting=c.lighting(c.user,room);
    const auto* palette=c.palette(c.user,lighting);
    return {scene,room,backdrop,palette,scratch};
}
void frame_update_cleanup(const FrameUpdateStateCallbacks& c,void* render,std::uint8_t* shadow) {
    auto current=[&] {return c.current_scene(c.user);};
    auto* scene=current();store(scene,0x2483f0,std::uint64_t(0));store(scene,0x2483f8,std::uint32_t(0));
    auto flags=load<std::uint8_t>(scene,0x3e5af4);
    if(flags&0x40) {
        const auto* asset=c.unlock_asset(c.user,0x12,"GoodLUcKMyFriEnd");
        if(asset&&(*asset&0xc0)!=0x40)c.asset_754b0(c.user,0x10,0x12,0);
        scene=current();flags=load<std::uint8_t>(scene,0x3e5af4)&0xbf;store(scene,0x3e5af4,flags);
    }
    if((flags&0x80)||(load<std::uint8_t>(scene,0x3e5af5)&1)) {
        const bool first=(flags&0x80)!=0;const unsigned asset_id=first?0x1e:0x115;
        const unsigned handle_offset=first?0x248858:0x3e58b8;
        if(load<std::uintptr_t>(render,handle_offset)==0) {
            const auto* asset=c.unlock_asset(c.user,asset_id,reinterpret_cast<const char*>(bytes(scene)+0xa8ab8));
            if(asset&&(*asset&0xc0)!=0x40)store(render,handle_offset,c.asset_74ae0(c.user,asset_id,0));
        }
        store(render,0x248788,load<std::uintptr_t>(render,handle_offset));
        store(render,0x248790,load<std::uintptr_t>(render,handle_offset+8));
        scene=current();const unsigned flag_offset=first?0x3e5af4:0x3e5af5;
        store(scene,flag_offset,std::uint8_t(load<std::uint8_t>(scene,flag_offset)&(first?0x7f:0xfe)));
    }
    const auto* source=bytes(scene)+0x93670;
    for(std::size_t i=0;i<0x8958;++i)shadow[i]=std::uint8_t(~source[i]);
    if(load<std::uint8_t>(scene,0x93608)==0)store(scene,0x9360c,load<std::uint32_t>(scene,0x9360c)+1);
    store(scene,0x46b5a0,load<std::uint64_t>(scene,0x46b5a0)+1);
}
}
