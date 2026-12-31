// Standalone math and visibility checks, independent of the disc and GPU.
#include "native/world.hpp"
#include <cassert>
using namespace cttr;
using namespace cttr::world;

static void onlineProjection() {
    // Sky and track alternate between seats. The shadow resolve writes
    // a separate scissor and must not switch the camera for the next strip.
    struct Quad { std::uint64_t half[2]; };
    Quad packet[]={{{0x1000000000008002ull,0xe}},{{0,0x18}},{{0xdf0000027f0000ull,0x40}}};
    RacePass pass;
    pass.registers(packet,3);
    assert(pass.panel==1);
    packet[2]={{0x1bf00e0027f0000ull,0x41}};
    pass.registers(packet,3);
    assert(pass.panel==1);
    packet[2].half[1]=0x40;
    pass.registers(packet,2); // truncated
    assert(pass.panel==1);
    pass.registers(packet,3);
    assert(pass.panel==2);
    packet[2].half[0]=0x1bf0000027f0000ull;
    pass.registers(packet,3);
    assert(!pass.panel);

    for (unsigned panel:{1u,2u}) {
        CameraSelection selected;
        selected.submit(7,panel,1);
        selected.submit(8,panel,1);
        assert(selected.owner==6+panel);
        selected.submit(20,panel,3);
        selected.submit(21,panel,3);
        assert(selected.owner==19+panel);
        selected.submit(42,0,3);
        assert(selected.owner==42 && !selected.panel);

        Pose packetCamera{{1,0,0},{0,1,0},{0,0,1},{5,1,4},.36f,.625f};
        packetCamera.panel=panel;
        const int y=panel==1?31000:34584;
        const auto before=packetCamera.position(96,y-packetCamera.centerY(),.1f);
        Pose projected=packetCamera;
        projected.fx*=2.f;
        projected.fy*=2.f;
        const auto error=projected.position(192,48,.1f)-before;
        assert(error.dot(error)<1e-8f);
    }
}

static void combinedVehicle() {
    std::vector<unsigned char> ram(0x2000000);
    auto word=[&](unsigned at,unsigned n){std::memcpy(ram.data()+at,&n,4);};
    constexpr unsigned roster=0x600000,car=0x650000;
    word(0x50d8f0,roster);
    word(roster+0x190,2);
    for(unsigned i=0;i<2;++i) {
        const unsigned racer=0x610000+i*0x1000;
        const unsigned model=car+i*0x1000;
        const unsigned physics=0x670000+i*0x1000;
        const unsigned collider=0x690000+i*0x1000;
        word(roster+16+4*i,racer);
        word(racer,0x53ad10);
        word(racer+28,model);
        word(model,0x53e030);
        word(model+8,0x53e018);
        word(model+12,0x53e000);
        for(unsigned j=0;j<4;j++) word(model+0x124+j*20,0x3f800000);
        word(model+0x114,physics);
        word(physics+0x64,model);
        word(physics+0x68,collider);
        word(collider,0x58d200);
        word(collider+72,model);
    }
    ActorRegistry registry;
    Pose frame{};
    frame.race=true;
    for (unsigned panel : {0u,1u,2u}) {
        frame.panel=panel;
        registry.capture(ram.data(),frame);
        assert(frame.count==2);
        word(0x610000+28,car+0x1000);
        registry.capture(ram.data(),frame);
        assert(frame.count==1 && frame.find(car+0x1000) && !frame.find(car));
        word(0x610000+28,car);
        registry.capture(ram.data(),frame);
        assert(frame.count==2);
    }
}

static void wheelMotion() {
    Actor a{};
    a.wheelCount=5;
    for(int j=0;j<5;++j) {
        a.wheel[j]={float(j%2)*2-1,-.4f,float(j/2)*3-2};
        a.axle[j]={1,0,0};
    }
    assert(a.wheelAt({-1.1f,.2f,-2})==0);
    assert(a.wheelAt({1.2f,-.5f,1})==3);
    assert(a.wheelAt({0,-.4f,1})==-1);
    assert(a.wheelAt({1,.4f,1})==-1);
    assert(a.wheelAt({-1,.4f,4})==4);
    a.wheelCount=6;
    a.wheel[5]={1,-.4f,4};
    a.axle[5]={1,0,0};
    assert(a.wheelAt({1,-.4f,4})==5);
    assert(a.wheelAt({-1,.4f,4})==-1);
    a.wheelCount=0;
    assert(a.wheelAt({1,-.4f,1})==-1);
}

static void shadowVolumes() {
    struct Vertex {
        struct { unsigned char R,G,B,A; float Q; } RGBAQ;
    };
    const Vertex front{{255,255,255,0,1.f}}, back{{8,8,8,0,1.f}};
    Vertex mask[]={front,front,front,back,back,back};
    assert(volumeColors(mask,6));

    // At a low angle in the Midway, clipped and ordinary triangles
    // alternate in the same pass as the character idles.
    mask[0].RGBAQ.Q=1.17549435e-38f;
    mask[1].RGBAQ.Q=4.84782f;
    mask[2].RGBAQ.Q=.0634868f;
    for (int i=0;i<3;i++) mask[i].RGBAQ.A=1;
    assert(volumeColors(mask,6));
    assert(!volumeColors(mask,3));
    mask[5].RGBAQ.A=2;
    assert(!volumeColors(mask,6));
    mask[5]={{8,8,9,0,1.f}};
    assert(!volumeColors(mask,6));
    mask[5]={{9,9,9,0,1.f}};
    assert(!volumeColors(mask,6));
}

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

// Compare with the original per-face path, including partial groups, a
// distant tile between two nearby tiles and a triangle spanning the grid.
static void staticCasters() {
    using namespace cttr::gpu;
    Geometry indexed,reference;
    Pose camera{{1,0,0},{0,1,0},{0,0,1},{0,0,0},1,1};
    indexed.level="test";
    std::strcpy(camera.level,"test");
    indexed.tiles={{{-80,-80,-80},{80,80,80},65},
                   {{0,0,250},{1,1,250},1},
                   {{-100,-100,-100},{100,100,100},1},
                   {{-100,-100,-100},{100,100,100},1}};
    for(int i=0;i<65;++i) {
        Vec v=across*(i<32 ? 50.f : -25.f)+along*float(i%32-16);
        indexed.track.push_back({v,v+along,v+across});
    }
    indexed.track.push_back({{0,0,250},{1,0,250},{0,1,250}});
    indexed.track.push_back({across*80,across*(-80),along});
    indexed.track.push_back({{2,0,0},{2,1,0},{2,0,1}});
    indexed.start(true);
    indexed.add({0,0,2},{1,0,2},{0,1,2});
    indexed.finish(camera);
    assert(indexed.submitted==67 && indexed.faces.size()==1);
    assert(indexed.ranges.size()==2);
    assert(indexed.ranges[0].first==0 && indexed.ranges[0].end==65);
    assert(indexed.ranges[1].first==66 && indexed.ranges[1].end==68);
    const auto revision=indexed.revision;
    reference.faces=indexed.faces;
    for(unsigned i=0;i<indexed.track.size();++i)
        if(i!=65) reference.faces.push_back(indexed.track[i]);

    for(float span:{28.f,92.f}) for(int i=-75;i<=75;++i) {
        Vec origin{float(i),float(i%11),3};
        indexed.projectSun(origin,span);
        reference.projectSun(origin,span);
        assert(indexed.upload.size()==reference.upload.size());
        for(size_t j=0;j<indexed.upload.size();++j) {
            const auto &a=indexed.upload[j],&b=reference.upload[j];
            assert(a.x==b.x && a.y==b.y && a.z==b.z && a.w==b.w);
        }
        indexed.prepareCube(origin,4);
        reference.prepareCube(origin,4);
        assert(indexed.localFaces.size()==reference.localFaces.size());
        for(size_t j=0;j<indexed.localFaces.size();++j)
            assert(!std::memcmp(&indexed.localFaces[j],&reference.localFaces[j],sizeof(Face)));
    }
    indexed.projectSun({},28,indexed.faces);
    assert(indexed.upload.size()==3); // character pass excludes the track
    indexed.start(false);
    indexed.visibleOnly=true;
    indexed.finish(camera);
    assert(indexed.active.empty() && indexed.submitted==indexed.faces.size());
    assert(indexed.ranges.empty() && indexed.revision==revision);
    indexed.start(true);
    camera.level[0]=0;
    indexed.finish(camera);
    indexed.projectSun({},28);
    assert(indexed.groups.empty() && indexed.upload.empty());
    assert(indexed.ranges.empty() && indexed.revision==revision+1);
}

static void shadowBatches() {
    using namespace cttr::gpu;
    const Face worldFace{{2,3,4},{1,2,3},{3,3,3}}, actorFace{{1,2,4},{1,3,4},{2,2,4}};
    ShadowBatch map{{&worldFace,1}}, actors{{&actorFace,1}};
    std::byte bytes[2*sizeof(Face)]{};
    std::uint64_t lastUse=0;
    ShadowUpload upload{bytes,4096,&lastUse,sizeof(bytes)};
    upload.stage(map.faces,actors.faces);
    upload.bind(map,actors);
    assert(map.address==4096 && actors.address==4096+sizeof(Face));
    assert(map.lastUse==&lastUse && actors.lastUse==&lastUse && lastUse==0);
    assert(!std::memcmp(bytes,&worldFace,sizeof(Face)));
    assert(!std::memcmp(bytes+sizeof(Face),&actorFace,sizeof(Face)));
    for (float span : {28.f,92.f}) {
        map.directional({1,2,3},span);
        assert(map.projection.span==span && map.projection.origin.y==2);
        assert(map.projection.sun.y==sun.y && map.projection.along.z==along.z);
    }
    for (int face=0;face<6;++face) {
        map.lamp({4,5,6},face);
        assert(map.projection.span==0 && map.projection.lampFace==float(face));
        assert(map.projection.origin.z==6);
    }
    upload.capacity=sizeof(bytes)-1;
    upload.stage(map.faces,actors.faces);
    ShadowBatch fallback{map.faces}, empty{};
    upload.bind(fallback,empty);
    assert(!fallback.lastUse && !fallback.address && !empty.lastUse);
}

static void parallelCasters() {
    Scene scene;
    scene.pose.forward={0,0,1};
    scene.mesh.faces={{{0,0,10},{1,0,10},{0,1,10}},{{0,0,31},{1,0,31},{0,1,31}}};
    // Leave the previous character upload intact across each worker job.
    scene.mesh.upload.push_back({1,2,3,4});
    for (int j=-3;j<=3;++j) {
        scene.pose.eye={float(j),0,0};
        scene.casters.start([&]{scene.projectCascades();});
        scene.emit({0,0,10},{1,1,1},6);
        scene.casters.wait();
        scene.casters.wait(); // The receiver and the frame end can both wait.
        assert(scene.mesh.upload.size()==1 && scene.mesh.upload[0].w==4);
        gpu::Geometry serial;
        serial.faces=scene.mesh.faces;
        for (int i=0;i<2;++i) {
            serial.projectSun(scene.origin(i),i ? 92.f : 28.f);
            auto& out=scene.directional[i];
            assert(!out.empty() && out.size()==serial.upload.size());
            assert(!std::memcmp(out.data(),serial.upload.data(),out.size()*sizeof(gpu::Vertex)));
        }
    }
}

int main() {
    combinedVehicle();
    wheelMotion();
    onlineProjection();
    shadowBatches();
    parallelCasters();
    staticCasters();
    shadowVolumes();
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
    assert(cache.outsideCount(camera)==1 && cache.submitted==1 && cache.faces.empty());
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
