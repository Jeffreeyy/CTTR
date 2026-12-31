#pragma once
// Included inside cttr after Pose. The EE thread owns this index; the GS
// queue receives only validated transforms. US build collision broad phase.
struct ActorRegistry {
    unsigned slots[64]{},used=0,cursor=0;
    char level[32]{};
    void capture(const unsigned char* ram,Pose& out) {
        auto word=[&](unsigned p){unsigned n;std::memcpy(&n,ram+p,4);return n;};
        auto vec=[&](unsigned p){Vec v;std::memcpy(&v,ram+p,12);return v;};
        auto owner=[&](unsigned p) {
            if(word(p)!=0x58d200) return 0u;
            unsigned a=word(p+72);
            if(a<0x600000 || a>0x1fffb00 || (a&15)) return 0u;
            return word(a)==0x53e030 || word(a)==0x56ec08 ? a:0u;
        };
        // A clash leaves the old solo colliders in memory beside the
        // combined model. Only the roster's live car owns the turret,
        // wheels and shadow. Both members of a team reference that car.
        auto valid=[](unsigned p){return p>=0x600000 && p<=0x1fff000 && !(p&3);};
        unsigned active[8]{},count=0;
        if(out.race && out.panel) {
            const auto roster=word(0x50d8f0);
            const auto n=valid(roster)?word(roster+0x190):0;
            if(n && n<=8) for(unsigned i=0;i<n;++i) {
                const auto racer=word(roster+0x10+4*i);
                const auto car=valid(racer) && word(racer)==0x53ad10 ? word(racer+28):0;
                const auto chassis=valid(car) && word(car)==0x53e030 ? word(car+0x114):0;
                const auto collider=valid(chassis) && word(chassis+0x64)==car ? word(chassis+0x68):0;
                if(valid(collider) && owner(collider)==car) active[count++]=collider;
            }
        }
        // Full pass on entry, then 1 MiB per field to find new spawns.
        // Keep the discovery rate of two 512 KiB scans while validating
        // the live actors and extracting their joints only once.
        bool changed=std::strcmp(level,out.level)!=0;
        if(changed) {
            std::memcpy(level,out.level,sizeof level);
            used=cursor=0;
        }
        constexpr unsigned start=0x600000,end=0x2000000-256,slice=0x100000;
        unsigned limit=changed?end:start+(cursor+1)*slice;
        if(limit>end) limit=end;
        for(unsigned p=start+cursor*slice;!count && p<limit && used<64;p+=16) {
            if(!owner(p)) continue;
            unsigned j=0;
            while(j<used && slots[j]!=p) ++j;
            if(j==used) slots[used++]=p;
        }
        if(!count) cursor=limit==end?0:cursor+1;
        out.count=0;
        for(unsigned j=0;j<(count?count:used);) {
            unsigned p=count?active[j]:slots[j],id=owner(p);
            if(!id) {if(count) ++j; else slots[j]=slots[--used];continue;}
            ++j;
            if(out.count>=16 || out.find(id)) continue;
            Vec lo=vec(p+8),hi=vec(p+20),size=hi-lo;
            if(!count && !(size.x>.2f && size.y>.2f && size.z>.2f && size.dot(size)<144)) continue;
            Actor a{id,word(id)==0x53e030,(lo+hi)*.5f,{1,0,0},{0,1,0},{0,0,1}};
            if(a.kart) {
                if(word(id+8)!=0x53e018 || word(id+12)!=0x53e000 || word(id+0x160)!=0x3f800000) continue;
                a.right=vec(id+0x124);a.up=vec(id+0x134);a.forward=vec(id+0x144);
                Vec center=vec(id+0x154),delta=center-a.center;
                if(!((count || delta.dot(delta)<9) && std::abs(a.right.cross(a.up).dot(a.forward)-1)<.02f &&
                     std::abs(a.forward.dot(a.forward)-1)<.02f && std::abs(a.up.dot(a.up)-1)<.02f)) continue;
                a.center=center;
            }
            unsigned rig=0;
            if(a.kart) {
                // Follow the racer to its actual driver. Reject unused cars
                // in the same team and stale references during transitions.
                unsigned racer=word(id+0x414);
                if(valid(racer) && word(racer)==0x53ad10 &&
                   (word(racer+28)==id || word(racer+32)==id)) {
                    unsigned driver=word(racer+20);
                    if(valid(driver) && word(driver+0x44)==racer) rig=word(driver+0x1dc);
                }
                unsigned physics=word(id+0x114);
                if(valid(physics) && word(physics+0x64)==id) {
                    unsigned wheels=word(physics+0x138);
                    if(wheels<=Actor::maxWheels) for(unsigned k=0;k<wheels;++k) {
                        unsigned w=word(physics+0x120+k*4);
                        if(!valid(w) || word(w+0x50)!=w+0x5c) continue;
                        Vec v=a.relative(vec(w+0x8c)),axis=vec(w+0x5c);
                        if(!(v.dot(v)<25 && std::abs(axis.dot(axis)-1)<.02f)) continue;
                        a.wheel[a.wheelCount]=v;
                        a.axle[a.wheelCount++]={axis.dot(a.right),axis.dot(a.up),axis.dot(a.forward)};
                    }
                }
            } else {
                rig=word(id+0x2bc);
                Vec heading=vec(id+20);
                if(std::abs(heading.dot(heading)-1)<.02f && std::abs(heading.y)<.2f) {
                    a.forward=Vec{heading.x,0,heading.z}.unit();
                    a.right=a.up.cross(a.forward);
                }
            }
            if(valid(rig) && word(rig)==0x5786e8) {
                unsigned skeleton=word(rig+8),palette=word(rig+28),n=word(rig+12);
                if(valid(skeleton) && valid(palette) && word(skeleton)==0x57d7b0 &&
                   n==word(skeleton+16) && n==(a.kart?50u:39u) &&
                   word(skeleton+8)==(a.kart?0xb945dbc7u:0x887e54cdu)) {
                    // Model-space palette after hierarchy evaluation. These
                    // two rigs have distinct joint orders and face local -Z.
                    constexpr unsigned driver[]={20,27,28,30,29,33,34,35,36,37,39,41,42,43,47,21,22,23,6,24,25,26,2};
                    constexpr unsigned walker[]={3,12,28,30,29,33,34,13,14,15,17,19,20,21,25,4,5,6,7,8,9,10,11};
                    Vec offset=a.kart?Vec{.3f,-.97f,-.36f}:Vec{0,-.5f,0};
                    a.animated=true;
                    for(unsigned k=0;k<Actor::joints;++k) {
                        auto m=palette+64*(a.kart?driver[k]:walker[k]);
                        Vec v=vec(m+48);
                        if(word(m+60)!=0x3f800000 || !(v.dot(v)<36)) {a.animated=false;break;}
                        a.joint[k]=offset+Vec{-v.x,v.y,-v.z};
                    }
                }
            }
            Vec d=a.center-out.eye;
            if(d.dot(d)<176*176) out.actors[out.count++]=a;
        }
    }
};
