#include "animalwell/geometry_queries.h"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {
void require(bool okay,const char* why) {if(!okay)throw std::runtime_error(why);}
struct Segment {unsigned char byte;unsigned size;};
std::vector<unsigned char> bytes(std::initializer_list<Segment> segments) {
    std::vector<unsigned char> result;
    for(auto s:segments)result.insert(result.end(),s.size,s.byte);
    return result;
}
}
int main() {
    try {
        auto state=std::make_unique<AwGeometryState>();
        std::array<AwVertexBlock,5> blocks{};
        const unsigned sizes[]={64,31,32,96,64};
        for(unsigned i=0;i<blocks.size();++i) {
            blocks[i].used_bytes=sizes[i];
            std::memset(blocks[i].vertices,0xa0+i,sizes[i]);
        }
        blocks[0].next=&blocks[1];
        state->heads[0]=&blocks[0];state->tails[0]=&blocks[1];
        state->heads[4]=state->tails[4]=&blocks[2];
        state->heads[8]=state->tails[8]=&blocks[3];
        state->heads[52]=state->tails[52]=&blocks[4];
        std::fill(std::begin(state->counts),std::end(state->counts),0xabcdefu);
        const auto original_blocks=blocks;
        std::array<unsigned char,512> output;
        auto check=[&](std::uint64_t mask,unsigned vertices,const std::vector<unsigned char>& expected,
                       unsigned at4,unsigned at8,unsigned at52) {
            output.fill(0xcd);
            require(aw_pack_geometry_selected(state.get(),output.data(),32,mask)==vertices,"per-block vertex division");
            require(std::equal(expected.begin(),expected.end(),output.begin()),"selected stream order and bytes");
            require(std::all_of(output.begin()+expected.size(),output.end(),[](auto b){return b==0xcd;}),"output suffix retained");
            require(state->starts[0]==0&&state->starts[4]==at4&&state->starts[8]==at8&&state->starts[52]==at52,"starts include omitted and last bins");
            require(std::all_of(std::begin(state->counts),std::end(state->counts),[](auto n){return n==0xabcdefu;}),"CPU counts retained");
            require(!std::memcmp(blocks.data(),original_blocks.data(),sizeof blocks),"source blocks and links retained");
        };
        const auto full=bytes({{0xa0,64},{0xa1,31},{0xa2,32},{0xa3,96},{0xa4,64}});
        check(UINT64_MAX,8,full,2,3,6);
        check(~(UINT64_C(1)<<4),7,bytes({{0xa0,64},{0xa1,31},{0xa3,96},{0xa4,64}}),2,2,5);
        check((UINT64_C(1)<<4)|(UINT64_C(1)<<8),4,bytes({{0xa2,32},{0xa3,96}}),0,1,4);
        check(0,0,{},0,0,0);
        check(UINT64_MAX<<53,0,{},0,0,0);
        std::fill(std::begin(state->starts),std::end(state->starts),0xf00du);
        require(aw_pack_geometry_selected(state.get(),nullptr,32,UINT64_MAX)==0,"null output");
        require(std::all_of(std::begin(state->starts),std::end(state->starts),[](auto n){return n==0xf00du;}),"null output leaves starts intact");
        output.fill(0xcd);
        require(aw_pack_geometry(state.get(),output.data(),32)==8&&std::equal(full.begin(),full.end(),output.begin()),"legacy full-pack entry");
        // Earlier copies can overwrite a later source; preserve memmove order.
        require(aw_pack_geometry(state.get(),blocks[2].vertices,32)==8,"aliased pack count");
        const auto aliased=bytes({{0xa0,64},{0xa1,31},{0xa0,32},{0xa3,96},{0xa4,64}});
        require(std::equal(aliased.begin(),aliased.end(),blocks[2].vertices),"aliased later-source semantics");
        std::puts("PASS geometry upload selection: sparse/full/empty/high masks, all53 starts, partial blocks, null output, source retention and alias order");
    } catch(const std::exception& e) {std::fprintf(stderr,"FAIL %s\n",e.what());return 1;}
}
