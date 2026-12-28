// Standalone math and visibility checks, independent of the disc and GPU.
#include "native/world.hpp"
#include <cassert>
using namespace cttr;
using namespace cttr::world;
static void actorDiscovery() {
    // A walker spawned near the end of RAM just after the entry scan must
    // be seen within one pass (26 fields), then disappear on the next field.
    std::vector<unsigned char> ram(0x2000000);
    ActorRegistry registry;
    Pose scene{};
    std::strcpy(scene.level,"onfoot_test");
    registry.capture(ram.data(),scene);
    assert(scene.count==0);
    constexpr unsigned slot=0x1fffe00, actor=0x800000;
    auto put=[&](unsigned address, auto value) {
        std::memcpy(ram.data()+address,&value,sizeof value);
    };
    put(slot,0x58d200u);
    put(slot+72,actor);
    put(slot+20,Vec{1,1,1});
    put(actor,0x56ec08u);
    for (int i=0;i<26;++i) registry.capture(ram.data(),scene);
    assert(scene.count==1 && scene.find(actor));
    put(slot,0u);
    registry.capture(ram.data(),scene);
    assert(scene.count==0);
    put(slot,0x58d200u);
    std::strcpy(scene.level,"onfoot_other");
    registry.capture(ram.data(),scene);
    assert(scene.count==1 && scene.find(actor));
}

int main() {
    actorDiscovery();
    Pose pose{{0,0,-1},{0,1,0},{1,0,0},{5,1,4},.5f,2.f};
    Vec p=pose.position(1280,-1792,.25f);
    assert(p.x==9 && p.y==2 && p.z==2);
    pose.eye={1,1,4};
    assert((pose.position(640,-896,.125f)-p).dot(pose.position(640,-896,.125f)-p)<1e-8f);

    DepthMap map(128,12);
    map.clear({});
    float weight=0;
    assert(map.coverage({},1,weight)==0);
    map.triangle(sun-across-along,sun+across-along,sun+along);
    assert(map.coverage({},1,weight)==1 && weight==1);
    assert(map.coverage(sun*2,1,weight)==0);
    assert(map.coverage(across*20,1,weight)==0 && weight==0);
    map.clear({});
    assert(map.coverage({},1,weight)==0);

    Cube cube;
    Vec dirs[]={{1,0,0},{0,1,0},{0,0,1}};
    for(int i=0;i<3;i++) for(float sign:{-1.f,1.f}) {
        Vec light{14,3,-8};
        cube.begin({light,{1,1,1},6});
        Vec d=dirs[i]*sign,u=dirs[(i+1)%3],v=dirs[(i+2)%3];
        Vec c=light+d;
        cube.triangle(c-u-v,c+u-v,c+v);
        assert(cube.coverage(light+d*2)>.99f);
        assert(cube.coverage(light+d*.5f)==0);
        assert(cube.coverage(light-d*2)==0);
    }
    gpu::Geometry cache;
    cache.history=true;
    Pose camera{{1,0,0},{0,1,0},{0,0,1},{0,0,0},1,1};
    for (int i=0;i<4;i++) {
        cache.start(false);
        cache.add({0,0,4},{1,0,4},{0,1,4});
        cache.finish(camera);
        assert(cache.retained==0);
    }
    cache.start(false);
    camera.eye.x=6;
    cache.finish(camera);
    assert(cache.retained==1 && cache.faces.size()==1);
    cache.start(true);
    cache.finish(camera);
    assert(cache.faces.empty() && cache.cache.empty());
    for (int i=0;i<60;++i) cache.start(true);
    assert(cache.cache.empty());
    cache.add({0,0,4},{1,0,4},{0,1,4});
    assert(cache.cache.size()==32768);
    // A cold camera has no draw history. A tile behind it must reach both
    // shadow passes, while distant tiles and objects outside lamp reach do not.
    cache.level="test";
    std::strcpy(camera.level,"test");
    camera.eye={};
    cache.tiles={{{0,0,-3},{1,1,-3},1},{{0,0,240},{1,1,240},1}};
    cache.track={{{0,0,-3},{1,0,-3},{0,1,-3}},{{0,0,240},{1,0,240},{0,1,240}}};
    cache.start(true);
    cache.finish(camera);
    assert(cache.unseen==1 && cache.submitted==1 && cache.faces.size()==1);
    cache.prepareCube({},4);
    assert(cache.localFaces.size()==1);
    cache.prepareCube({},2);
    assert(cache.localFaces.empty());
    cache.start(true);
    camera.level[0]=0;
    cache.finish(camera);
    assert(cache.faces.empty());
    std::puts("World coordinates, depth, cube faces and off-screen cache passed");
}
